#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <stdexcept>
#include <vector>

#include "db/access/lsm/lsm.h"
#include "db/access/lsm/sstable.h"
#include "db/access/lsm/types.h"
#include "tests/utils/lsm_utils.h"

namespace db::lsm {
namespace {

TEST(LSM, PutGet) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);

  UserKey k1{'a'};
  Value v1{1};

  EXPECT_EQ(lsm->Get(k1), std::nullopt);

  lsm->Put(k1, v1);
  EXPECT_EQ(lsm->Get(k1), v1);
}

TEST(LSM, Delete) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);

  UserKey k1{'a'};
  Value v1{1};

  lsm->Put(k1, v1);
  EXPECT_EQ(lsm->Get(k1), v1);

  lsm->Delete(k1);
  EXPECT_EQ(lsm->Get(k1), std::nullopt);

  lsm->Put(k1, v1);
  EXPECT_EQ(lsm->Get(k1), v1);
}

TEST(LSM, PutGetWithFlushing) {
  LsmOptions options;
  options.memtable_bytes = 32;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(options, files_provider, sstable_factory);

  uint32_t total_keys = 0;
  for (int i = 0; i <= 10; ++i) {
    UserKey key{static_cast<uint8_t>('a' + i)};
    Value value{static_cast<uint8_t>(i)};
    lsm->Put(key, value);
    ++total_keys;
    if (files_provider->NumLevels() > 0) {
      break;
    }
  }

  ASSERT_EQ(files_provider->NumLevels(), 1);
  ASSERT_EQ(files_provider->NumTables(0), 1);

  for (uint32_t i = 0; i < total_keys; ++i) {
    UserKey key{static_cast<uint8_t>('a' + i)};
    Value value{static_cast<uint8_t>(i)};
    ASSERT_EQ(lsm->Get(key), value) << "i = " << i;
  }
}

TEST(LSM, FlushPersistsPendingMemtable) {
  auto sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);
  UserKey key{1};
  Value value{10};

  lsm->Put(key, value);
  ASSERT_EQ(files_provider->NumLevels(), 0);

  lsm->Flush();
  ASSERT_EQ(files_provider->NumLevels(), 1);
  ASSERT_EQ(files_provider->NumTables(0), 1);
  EXPECT_EQ(files_provider->GetTableMetadata(0, 0).max_sequence_number, 1);

  lsm.reset();
  std::shared_ptr<ILSM> reopened = MakeLsm(LsmOptions{}, files_provider, sstable_factory);
  EXPECT_EQ(reopened->Get(key), value);
}

TEST(LSM, FlushIsIdempotentForEmptyMemtable) {
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, MakeSSTableFileFactory());

  lsm->Flush();
  lsm->Flush();
  EXPECT_EQ(files_provider->NumLevels(), 0);

  lsm->Put(UserKey{1}, Value{10});
  lsm->Flush();
  ASSERT_EQ(files_provider->NumTables(0), 1);

  lsm->Flush();
  EXPECT_EQ(files_provider->NumTables(0), 1);
}

TEST(LSM, MultipleFlushesLatestWins) {
  LsmOptions options;
  options.memtable_bytes = 16'000;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 1'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng));
    values.push_back(GenerateRandomKey(rng));
  }

  std::map<UserKey, Value> expected_state;

  const int operations = 20'000;
  for (int i = 0; i < operations; ++i) {
    int operation = rng() % 10;
    UserKey key = keys[rng() % keys.size()];
    if (operation <= 7) {
      Value value = values[rng() % values.size()];
      lsm->Put(key, value);
      expected_state[key] = value;
    } else if (operation == 8) {
      lsm->Delete(key);
      expected_state.erase(key);
    } else {
      std::optional<Value> result = lsm->Get(key);
      if (expected_state.count(key) > 0) {
        ASSERT_EQ(result, expected_state[key]);
      } else {
        ASSERT_EQ(result, std::nullopt);
      }
    }
  }
}

TEST(LSM, LevelsStructureScalesCorrectly) {
  LsmOptions options;
  options.memtable_bytes = 50;
  options.max_sstable_size = 128;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();

  for (int n : {(1 << 7), (1 << 10), (1 << 12)}) {
    auto files_provider = std::make_shared<TestVectorLevelsProvider>();
    std::shared_ptr<ILSM> lsm = MakeLsm(options, files_provider, sstable_factory);

    for (int i = 0; i < n; i++) {
      // Distinct keys: otherwise garbage collection collapses the overwritten versions and the tree stays small.
      UserKey k{static_cast<uint8_t>(i >> 8), static_cast<uint8_t>(i)};
      Value v{static_cast<uint8_t>(i)};
      lsm->Put(k, v);
    }

    size_t levels = files_provider->NumLevels();
    uint64_t capacity = options.l0_capacity;
    bool has_multiple_files = false;
    for (size_t level = 0; level < levels; ++level) {
      EXPECT_LT(files_provider->NumTables(level), capacity);
      has_multiple_files |= level > 0 && files_provider->NumTables(level) > 1;
      capacity *= options.level_size_multiplier;
    }
    EXPECT_TRUE(has_multiple_files);
    EXPECT_GT(levels, 2u);
    EXPECT_LT(levels, log2(n));
    ASSERT_NO_FATAL_FAILURE(CheckInvariants(*files_provider, *sstable_factory, true));
  }
}

TEST(LSM, WriteAmplificationBounded) {
  LsmOptions options;
  options.memtable_bytes = 1024;
  options.max_sstable_size = 4096;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 3'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 10, 20));
  }

  uint64_t bytes_written_in_ideal_world = 0;

  const int operations = 6'000;
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);

    const uint32_t internal_key_size =
        sizeof(InternalKey::sequence_number) + sizeof(InternalKey::type) + sizeof(uint32_t) + key.size();
    const uint32_t value_size = sizeof(uint32_t) + value.size();

    bytes_written_in_ideal_world += internal_key_size + value_size;
  }

  uint64_t bytes_written_in_real_world = files_provider->TotalBytesInserted();

  double write_amplification = static_cast<double>(bytes_written_in_real_world) / bytes_written_in_ideal_world;
  EXPECT_LT(write_amplification, 8 * log2(operations));

  uint64_t bytes_read_in_read_world = files_provider->TotalBytesRead();
  EXPECT_LT(bytes_read_in_read_world, bytes_written_in_real_world);
}

TEST(LSM, SearchComplexityByKeyAge) {
  LsmOptions options;
  options.memtable_bytes = 124;
  options.max_sstable_size = 512;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 3'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 15, 15));
  }

  for (int i = 0; i < k_keys_count; ++i) {
    lsm->Put(keys[i], values[i]);
  }

  struct TestInfo {
    UserKey key;
    uint64_t reads_lower_bound;
    uint64_t reads_upper_bound;
  };

  std::vector<TestInfo> test_cases = {
      // Flushing after insertion may put the newest key in an SSTable instead of the memtable.
      TestInfo{.key = keys[k_keys_count - 1], .reads_lower_bound = 0u, .reads_upper_bound = 1u},
      TestInfo{.key = keys[k_keys_count - 256], .reads_lower_bound = 1, .reads_upper_bound = 5},
      TestInfo{.key = keys[0], .reads_lower_bound = 1, .reads_upper_bound = 10}  // oldest key
  };

  for (auto [key, min_expected_reads, max_expected_reads] : test_cases) {
    files_provider->ResetVisitCounters();

    auto result = lsm->Get(key);

    ASSERT_TRUE(result.has_value());

    uint64_t actual_visits = files_provider->TotalVisits();

    EXPECT_LE(min_expected_reads, actual_visits);
    EXPECT_LE(actual_visits, max_expected_reads);
  }
}

TEST(LSM, GetWithSequenceNumber) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{.memtable_bytes = 100}, files_provider, sstable_factory);

  UserKey k{1, 2, 3};
  Value v1{10};
  Value v2{20};
  Value v3{30};

  ASSERT_EQ(lsm->GetCurrentSequenceNumber(), 0);

  // One pin protects all historical reads below, including intermediate states.
  auto history = lsm->PinHistory();

  lsm->Put(k, v1);
  ASSERT_EQ(lsm->GetCurrentSequenceNumber(), 1);

  lsm->Put(k, v2);
  ASSERT_EQ(lsm->GetCurrentSequenceNumber(), 2);

  lsm->Delete(k);
  ASSERT_EQ(lsm->GetCurrentSequenceNumber(), 3);

  lsm->Put(k, v3);
  ASSERT_EQ(lsm->GetCurrentSequenceNumber(), 4);

  EXPECT_EQ(lsm->Get(k, 0), std::nullopt);
  EXPECT_EQ(lsm->Get(k, 1), v1);
  EXPECT_EQ(lsm->Get(k, 2), v2);
  EXPECT_EQ(lsm->Get(k, 3), std::nullopt);
  EXPECT_EQ(lsm->Get(k, 4), v3);
  EXPECT_EQ(lsm->Get(k), v3);
}

uint64_t TotalTableBytes(const TestVectorLevelsProvider& provider) {
  uint64_t total = 0;
  for (size_t level = 0; level < provider.NumLevels(); ++level) {
    for (size_t index = 0; index < provider.NumTables(level); ++index) {
      total += provider.PeekFile(level, index)->Size();
    }
  }
  return total;
}

TEST(LSM, CompactionDropsObsoleteVersions) {
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{.memtable_bytes = 1000}, files_provider, MakeSSTableFileFactory());

  // 20 keys overwritten 1000 times each: about 800 KB written, but only 20 live versions exist.
  const int distinct_keys = 20;
  uint64_t ingested = 0;
  for (int i = 0; i < 20'000; ++i) {
    UserKey key{static_cast<uint8_t>(i % distinct_keys)};
    Value value(20, static_cast<uint8_t>(i));
    lsm->Put(key, value);
    ingested += key.size() + value.size() + 17;
  }
  lsm->Flush();

  EXPECT_LT(TotalTableBytes(*files_provider), ingested / 10);
  ASSERT_NO_FATAL_FAILURE(CheckInvariants(*files_provider, *MakeSSTableFileFactory(), true));
  for (int i = 0; i < distinct_keys; ++i) {
    EXPECT_EQ(lsm->Get(UserKey{static_cast<uint8_t>(i)}), Value(20, static_cast<uint8_t>(20'000 - distinct_keys + i)));
  }
}

TEST(LSM, HistoryPinKeepsIntermediateVersionsThroughCompaction) {
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{.memtable_bytes = 200}, files_provider, MakeSSTableFileFactory());

  UserKey key{1};
  lsm->Put(key, Value{1});
  auto history = lsm->PinHistory();
  uint64_t snapshot = history.SequenceNumber();

  for (int i = 2; i < 500; ++i) {
    lsm->Put(key, Value{static_cast<uint8_t>(i)});
    lsm->Put(UserKey{2}, Value{static_cast<uint8_t>(i)});
  }
  lsm->Flush();

  EXPECT_EQ(lsm->Get(key, snapshot), Value{1});
  for (uint64_t i = 2; i < 500; ++i) {
    EXPECT_EQ(lsm->Get(key, 2 * i - 2), Value{static_cast<uint8_t>(i)});
  }
  EXPECT_EQ(lsm->Get(key), Value{static_cast<uint8_t>(499)});
  auto scan = lsm->Scan(std::nullopt, std::nullopt, snapshot);
  EXPECT_EQ(CollectAll(*scan), (std::vector<std::pair<UserKey, Value>>{{key, Value{1}}}));
}

TEST(LSM, TombstonesAreDroppedAtTheBottomLevel) {
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, MakeSSTableFileFactory());

  for (uint8_t i = 0; i < 10; ++i) {
    lsm->Put(UserKey{i}, Value{i});
  }
  lsm->Flush();
  for (uint8_t i = 0; i < 10; ++i) {
    lsm->Delete(UserKey{i});
  }
  lsm->Flush();  // L0 reaches 2 files; the output is the oldest data in the tree

  // Neither the values nor the tombstones that shadowed them have to be stored anymore.
  for (size_t level = 0; level < files_provider->NumLevels(); ++level) {
    EXPECT_EQ(files_provider->NumTables(level), 0) << "level " << level;
  }
  EXPECT_EQ(lsm->Get(UserKey{3}), std::nullopt);
}

TEST(LSM, TombstonesAreKeptWhileHistoryNeedsTheShadowedVersion) {
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, MakeSSTableFileFactory());

  for (uint8_t i = 0; i < 10; ++i) {
    lsm->Put(UserKey{i}, Value{i});
  }
  lsm->Flush();
  auto history = lsm->PinHistory();
  uint64_t snapshot = history.SequenceNumber();
  for (uint8_t i = 0; i < 10; ++i) {
    lsm->Delete(UserKey{i});
  }
  lsm->Flush();

  EXPECT_EQ(lsm->Get(UserKey{3}), std::nullopt);
  EXPECT_EQ(lsm->Get(UserKey{3}, snapshot), Value{3});
  ASSERT_EQ(files_provider->NumTables(1), 1);
}

TEST(LSM, ScanDoesNotOpenTablesOutsideTheRange) {
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{.l0_capacity = 100}, files_provider, MakeSSTableFileFactory());
  // Ten tables, each with its own key range.
  for (uint8_t table = 0; table < 10; ++table) {
    for (uint8_t i = 0; i < 10; ++i) {
      lsm->Put(UserKey{static_cast<uint8_t>(table * 10 + i)}, Value{1});
    }
    lsm->Flush();
  }

  files_provider->ResetVisitCounters();
  auto result = CollectAll(*lsm->Scan(UserKey{42}, UserKey{47}));
  EXPECT_EQ(result.size(), 5u);
  EXPECT_EQ(files_provider->TotalVisits(), 1u);
}

TEST(LSM, ReopenUsesPersistedMetadataWithoutReadingTables) {
  auto sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  UserKey key{1};
  Value old_value{10};
  Value new_value{20};

  {
    std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);
    lsm->Put(key, old_value);
    lsm->Flush();
  }

  files_provider->ResetVisitCounters();
  std::shared_ptr<ILSM> reopened = MakeLsm(LsmOptions{}, files_provider, sstable_factory);
  EXPECT_EQ(reopened->GetCurrentSequenceNumber(), 1);
  EXPECT_EQ(files_provider->TotalVisits(), 0);

  // Without a history pin the compaction triggered by the second flush would drop the old version.
  auto history = reopened->PinHistory();
  EXPECT_EQ(history.SequenceNumber(), 1);
  reopened->Put(key, new_value);
  reopened->Flush();

  EXPECT_EQ(reopened->GetCurrentSequenceNumber(), 2);
  EXPECT_EQ(reopened->Get(key, 1), old_value);
  EXPECT_EQ(reopened->Get(key), new_value);

  reopened.reset();
  files_provider->ResetVisitCounters();
  reopened = MakeLsm(LsmOptions{}, files_provider, sstable_factory);
  EXPECT_EQ(reopened->GetCurrentSequenceNumber(), 2);
  EXPECT_EQ(files_provider->TotalVisits(), 0);
  EXPECT_EQ(reopened->Get(key, 1), old_value);
  EXPECT_EQ(reopened->Get(key), new_value);
}

TEST(LSM, ScanMultipleKeys) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);

  UserKey k1{1};
  UserKey k2{2};
  UserKey k3{3};
  Value v1{10};
  Value v2{20};
  Value v3{30};

  lsm->Put(k3, v3);
  lsm->Put(k1, v1);
  lsm->Put(k2, v2);

  auto scan = lsm->Scan(std::nullopt, std::nullopt);
  auto result = CollectAll(*scan);
  std::vector<std::pair<UserKey, Value>> expected = {{k1, v1}, {k2, v2}, {k3, v3}};

  ASSERT_EQ(result, expected);
}

TEST(LSM, ScanWithRange) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);

  for (int i = 0; i < 10; ++i) {
    lsm->Put(UserKey{static_cast<uint8_t>(i)}, Value{static_cast<uint8_t>(i * 10)});
  }

  auto scan = lsm->Scan(UserKey{3}, UserKey{7});
  auto result = CollectAll(*scan);
  std::vector<std::pair<UserKey, Value>> expected = {
      {UserKey{3}, Value{30}},
      {UserKey{4}, Value{40}},
      {UserKey{5}, Value{50}},
      {UserKey{6}, Value{60}},
  };

  ASSERT_EQ(result, expected);
}

TEST(LSM, ScanSkipsTombstones) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);

  UserKey k1{1};
  UserKey k2{2};
  UserKey k3{3};
  Value v1{10};
  Value v2{20};
  Value v3{30};

  lsm->Put(k1, v1);
  lsm->Put(k2, v2);
  lsm->Put(k3, v3);

  lsm->Delete(k2);

  auto scan = lsm->Scan(std::nullopt, std::nullopt);
  auto result = CollectAll(*scan);
  std::vector<std::pair<UserKey, Value>> expected = {{k1, v1}, {k3, v3}};

  ASSERT_EQ(result, expected);
}

TEST(LSM, ScanDeduplicatesVersions) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{}, files_provider, sstable_factory);

  UserKey k{1};
  Value v1{10};
  Value v2{20};
  Value v3{30};

  lsm->Put(k, v1);
  lsm->Put(k, v2);
  lsm->Put(k, v3);

  auto scan = lsm->Scan(std::nullopt, std::nullopt);
  auto result = CollectAll(*scan);
  std::vector<std::pair<UserKey, Value>> expected = {{k, v3}};

  ASSERT_EQ(result, expected);
}

TEST(LSM, ScanAcrossLevels) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{.memtable_bytes = 1000}, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 1000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 100, 200));
  }

  std::map<UserKey, Value> expected_state;

  const int operations = 3000;
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);
    expected_state[key] = value;
  }

  auto scan = lsm->Scan(std::nullopt, std::nullopt);
  auto result = CollectAll(*scan);

  std::vector<std::pair<UserKey, Value>> expected;
  for (const auto& [key, value] : expected_state) {
    expected.emplace_back(key, value);
  }

  ASSERT_EQ(result, expected);
}

TEST(LSM, ScanWithSequenceNumber) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeLsm(LsmOptions{.memtable_bytes = 1000}, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 1000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 100, 200));
  }

  std::map<UserKey, Value> expected_state;

  const int operations = 3000;
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);
    expected_state[key] = value;
  }

  auto history = lsm->PinHistory();
  auto sequence_number = history.SequenceNumber();
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);
  }

  auto scan = lsm->Scan(std::nullopt, std::nullopt, sequence_number);
  auto result = CollectAll(*scan);

  std::vector<std::pair<UserKey, Value>> expected;
  for (const auto& [key, value] : expected_state) {
    expected.emplace_back(key, value);
  }

  ASSERT_EQ(result, expected);
}

}  // namespace
}  // namespace db::lsm
