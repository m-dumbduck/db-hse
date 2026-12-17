#include <gtest/gtest.h>

#include <map>
#include <random>
#include <vector>

#include "db/access/lsm/compaction.h"
#include "db/access/lsm/lsm.h"
#include "db/access/lsm/sstable.h"
#include "db/access/lsm/types.h"
#include "db/storage/memory_file.h"
#include "tests/utils/lsm_utils.h"

namespace db::lsm {
namespace {

TEST(LSMGranular, PickerIncludesOverlapsAndDropsTombstonesOnlyAtBottom) {
  TestVectorLevelsProvider levels;
  auto add = [&](size_t level, uint8_t min_key, uint8_t max_key) {
    // Deliberately empty files: selection must use metadata without reading their contents.
    levels.InsertTableFile(level, levels.NumTables(level), std::make_shared<MemoryFile>(),
                           SSTableMetadata{.min_key = UserKey{min_key}, .max_key = UserKey{max_key}});
  };
  add(0, 10, 20);
  add(0, 90, 99);
  add(1, 0, 15);
  add(1, 16, 30);
  add(1, 40, 50);
  add(2, 60, 70);  // Even a disjoint deeper file prevents dropping tombstones.
  auto plan = MakeGranularCompactionPicker(LsmOptions{})->Pick(levels);
  ASSERT_TRUE(plan);
  ASSERT_EQ(plan->inputs.size(), 3u);
  EXPECT_EQ(plan->inputs[0].file, levels.PeekFile(0, 0));
  EXPECT_EQ(plan->inputs[1].file, levels.PeekFile(1, 0));
  EXPECT_EQ(plan->inputs[2].file, levels.PeekFile(1, 1));
  EXPECT_EQ(plan->target_level, 1u);
  EXPECT_EQ(plan->insert_position, 0u);
  EXPECT_FALSE(plan->drop_tombstones);
  EXPECT_EQ(levels.NumTables(0), 2u);
  EXPECT_EQ(levels.NumTables(1), 3u);

  levels.EraseTable(2, 0);
  plan = MakeGranularCompactionPicker(LsmOptions{})->Pick(levels);
  ASSERT_TRUE(plan);
  EXPECT_TRUE(plan->drop_tombstones);
}

TEST(LSMGranular, PutGet) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(GranularLsmOptions{}, files_provider, sstable_factory);

  UserKey k1{'a'};
  Value v1{1};

  EXPECT_EQ(lsm->Get(k1), std::nullopt);

  lsm->Put(k1, v1);
  EXPECT_EQ(lsm->Get(k1), v1);
}

TEST(LSMGranular, Delete) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(GranularLsmOptions{}, files_provider, sstable_factory);

  UserKey k1{'a'};
  Value v1{1};

  lsm->Put(k1, v1);
  EXPECT_EQ(lsm->Get(k1), v1);

  lsm->Delete(k1);
  EXPECT_EQ(lsm->Get(k1), std::nullopt);

  lsm->Put(k1, v1);
  EXPECT_EQ(lsm->Get(k1), v1);
}

#if 0
TEST(LSMGranular, CompactsEmptyUserKeys) {
  GranularLsmOptions options;
  options.memtable_bytes = 16;
  options.max_sstable_size = 64;

  auto sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  auto lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  UserKey empty_key;
  Value value1{1};
  Value value2{2};
  Value value3{3};

  lsm->Put(empty_key, value1);
  auto history = lsm->PinHistory();  // keeps the first version readable at sequence number 1
  lsm->Put(empty_key, value2);
  lsm->Put(empty_key, value3);

  ASSERT_EQ(files_provider->NumTables(0), 1);
  ASSERT_EQ(files_provider->NumTables(1), 1);
  EXPECT_EQ(lsm->Get(empty_key, 1), value1);
  EXPECT_EQ(lsm->Get(empty_key), value3);
}
#endif

TEST(LSMGranular, MultipleFlushesLatestWins) {
  GranularLsmOptions options;
  options.memtable_bytes = 1'000;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 1'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng));
    values.push_back(GenerateRandomKey(rng));
  }

  std::map<UserKey, Value> expected_state;

  const int operations = 5'000;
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

#if 0
TEST(LSMGranular, CompactionKeepsVersionsOfOneKeyTogether) {
  GranularLsmOptions options;
  options.memtable_bytes = 1024;
  options.max_sstable_size = 30;
  options.l0_capacity = 2;

  auto sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  UserKey key{1};
  Value value1(16, 1);
  Value value2(16, 2);
  Value value3(16, 3);
  Value value4(16, 4);

  // One history pin keeps every subsequent version observable through compaction.
  lsm->Put(key, value1);
  auto history = lsm->PinHistory();
  lsm->Put(key, value2);
  lsm->Put(key, value3);
  lsm->Flush();

  // Explicit flushes make compaction independent of the automatic memtable flush policy.
  // The second L0 file moves the first three versions to L1, where they must stay in one
  // SSTable even though their combined size exceeds max_sstable_size.
  lsm->Put(key, value4);
  lsm->Flush();

  ASSERT_EQ(files_provider->NumTables(1), 1);
  auto reader = sstable_factory->FromFile(files_provider->PeekFile(1, 0));
  auto scan = reader->MakeScan();
  std::vector<std::pair<InternalKey, Value>> expected = {
      {InternalKey{key, 3, ValueType::kValue}, value3},
      {InternalKey{key, 2, ValueType::kValue}, value2},
      {InternalKey{key, 1, ValueType::kValue}, value1},
  };
  EXPECT_EQ(CollectAll(*scan), expected);
  EXPECT_EQ(lsm->Get(key, 1), value1);
  EXPECT_EQ(lsm->Get(key, 2), value2);
  EXPECT_EQ(lsm->Get(key, 3), value3);
  EXPECT_EQ(lsm->Get(key, 4), value4);
}
#endif

TEST(LSMGranular, WriteAmplificationBounded) {
  GranularLsmOptions options;
  options.memtable_bytes = 1024;
  options.max_sstable_size = 4096;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 2'000;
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
  std::cerr << "bytes written = " << bytes_written_in_real_world << std::endl;

  double write_amplification = static_cast<double>(bytes_written_in_real_world) / bytes_written_in_ideal_world;
  EXPECT_LT(write_amplification, 8 * log2(operations));

  uint64_t bytes_read_in_read_world = files_provider->TotalBytesRead();
  EXPECT_LT(bytes_read_in_read_world, bytes_written_in_real_world);
}

TEST(LSMGranular, SearchComplexityByKeyAge) {
  GranularLsmOptions options;
  options.memtable_bytes = 128;
  options.max_sstable_size = 512;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 2'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 10, 20));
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
      TestInfo{.key = keys[0], .reads_lower_bound = 2, .reads_upper_bound = 10}  // oldest key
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

TEST(LSMGranular, GetWithSequenceNumber) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm =
      MakeGranularLsm(GranularLsmOptions{.memtable_bytes = 100}, files_provider, sstable_factory);

  UserKey k{1, 2, 3};
  Value v1{10};
  Value v2{20};
  Value v3{30};

  ASSERT_EQ(lsm->GetCurrentSequenceNumber(), 0);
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

TEST(LSMGranular, ScanMultipleKeys) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(GranularLsmOptions{}, files_provider, sstable_factory);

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

TEST(LSMGranular, ScanWithRange) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(GranularLsmOptions{}, files_provider, sstable_factory);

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

TEST(LSMGranular, ScanSkipsTombstones) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(GranularLsmOptions{}, files_provider, sstable_factory);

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

TEST(LSMGranular, ScanDeduplicatesVersions) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(GranularLsmOptions{}, files_provider, sstable_factory);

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

TEST(LSMGranular, ScanAcrossLevels) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm =
      MakeGranularLsm(GranularLsmOptions{.memtable_bytes = 128}, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 500;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 10, 20));
  }

  std::map<UserKey, Value> expected_state;

  const int operations = 1500;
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

TEST(LSMGranular, ScanWithSequenceNumber) {
  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm =
      MakeGranularLsm(GranularLsmOptions{.memtable_bytes = 128}, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 500;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 10, 20));
  }

  std::map<UserKey, Value> expected_state;

  const int operations = 1000;
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);
    expected_state[key] = value;
  }

  auto history = lsm->PinHistory();
  auto sequence_number = history.SequenceNumber();
  for (int i = 0; i < operations / 2; ++i) {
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

TEST(LSMGranular, Structure) {
  GranularLsmOptions options;
  options.memtable_bytes = 1024;
  options.max_sstable_size = 4096;
  options.l0_capacity = 2;
  options.level_size_multiplier = 2;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  // Many distinct keys: garbage collection removes overwritten versions, and the levels only fill up
  // when enough live data is left.
  const int k_keys_count = 6'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 10, 20));
  }

  const int operations = 12'000;
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);
  }

  ASSERT_NO_FATAL_FAILURE(CheckInvariants(*files_provider, *sstable_factory, true));
  uint64_t capacity = options.l0_capacity;
  for (size_t level = 0; level < files_provider->NumLevels(); ++level) {
    EXPECT_LT(files_provider->NumTables(level), capacity) << "level " << level;
    capacity *= options.level_size_multiplier;
  }
}

TEST(LSMGranular, L0IsCompactedOldestFirst) {
  GranularLsmOptions options;
  options.memtable_bytes = 64;
  options.max_sstable_size = 256;
  options.l0_capacity = 3;
  options.level_size_multiplier = 2;

  auto sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  auto lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  // The same small set of keys is overwritten over and over: if a newer L0 table were pushed to L1 before an older
  // one, an old version would end up above a newer one and Get would return stale data.
  std::vector<uint8_t> latest(8, 0);
  for (int round = 1; round <= 300; ++round) {
    uint8_t key = round % 8;
    lsm->Put(UserKey{key}, Value(10, static_cast<uint8_t>(round)));
    latest[key] = static_cast<uint8_t>(round);
  }
  for (uint8_t key = 0; key < 8; ++key) {
    ASSERT_EQ(lsm->Get(UserKey{key}), Value(10, latest[key]));
  }
  ASSERT_NO_FATAL_FAILURE(CheckInvariants(*files_provider, *sstable_factory, true));
}

TEST(LSMGranular, CompactionIsGranular) {
  GranularLsmOptions options;
  options.memtable_bytes = 1024;
  options.max_sstable_size = 4096;
  options.l0_capacity = 2;
  options.level_size_multiplier = 2;

  std::shared_ptr<ISSTableSerializer> sstable_factory = MakeSSTableFileFactory();
  auto files_provider = std::make_shared<TestVectorLevelsProvider>();
  std::shared_ptr<ILSM> lsm = MakeGranularLsm(options, files_provider, sstable_factory);

  std::vector<UserKey> keys;
  std::vector<Value> values;

  std::mt19937 rng(42);

  const int k_keys_count = 3'000;
  for (int i = 0; i < k_keys_count; ++i) {
    keys.push_back(GenerateRandomKey(rng, 5, 7));
    values.push_back(GenerateRandomKey(rng, 10, 20));
  }

  const int operations = 6'000;
  for (int i = 0; i < operations; ++i) {
    UserKey key = keys[rng() % keys.size()];
    Value value = values[rng() % values.size()];
    lsm->Put(key, value);

    uint64_t bytes_inserted = files_provider->TotalBytesInserted();
    EXPECT_LE(bytes_inserted, options.max_sstable_size * files_provider->NumLevels() * 20)
        << "levels = " << files_provider->NumLevels() << ", i = " << i << std::endl;

    files_provider->ResetBytesInserted();
  }
}

}  // namespace
}  // namespace db::lsm
