#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "db/access/lsm/sstable.h"
#include "db/storage/memory_file.h"
#include "tests/utils/counting_file.h"

namespace db::lsm {
namespace {

TEST(SSTable, Scan) {
  auto factory = MakeSSTableFileFactory();

  auto file = std::make_shared<db::MemoryFile>();

  UserKey a{'a'};
  UserKey b{'b'};
  Value v1{1};
  Value v2{2};
  Value v3{3};

  {
    // file must contain serialized sstable after this block
    auto builder = factory->NewFileBuilder(file);

    builder->Add(InternalKey{.user_key = a, .sequence_number = 5, .type = ValueType::kValue}, v3);
    builder->Add(InternalKey{.user_key = a, .sequence_number = 2, .type = ValueType::kDeletion}, {});
    builder->Add(InternalKey{.user_key = a, .sequence_number = 1, .type = ValueType::kValue}, v1);
    builder->Add(InternalKey{.user_key = b, .sequence_number = 6, .type = ValueType::kDeletion}, {});
    builder->Add(InternalKey{.user_key = b, .sequence_number = 4, .type = ValueType::kValue}, v2);
    builder->Finish();
  }

  auto sstable = factory->FromFile(file);

  auto it = sstable->MakeScan();
  std::vector<std::pair<InternalKey, Value>> all;
  while (true) {
    auto n = it->Next();
    if (!n.has_value()) {
      break;
    }
    all.push_back(*n);
  }

  std::vector<std::pair<InternalKey, Value>> expected{
      {InternalKey{.user_key = a, .sequence_number = 5, .type = ValueType::kValue}, v3},
      {InternalKey{.user_key = a, .sequence_number = 2, .type = ValueType::kDeletion}, {}},
      {InternalKey{.user_key = a, .sequence_number = 1, .type = ValueType::kValue}, v1},
      {InternalKey{.user_key = b, .sequence_number = 6, .type = ValueType::kDeletion}, {}},
      {InternalKey{.user_key = b, .sequence_number = 4, .type = ValueType::kValue}, v2},
  };

#if 1
  ASSERT_EQ(all.size(), expected.size());
  for (size_t i = 0; i < all.size(); ++i) {
    EXPECT_EQ(all[i], expected[i]) << "i = " << i;
  }
#else
  EXPECT_EQ(all, expected);
#endif
}

TEST(SSTable, Get) {
  auto factory = MakeSSTableFileFactory();

  auto file = std::make_shared<db::MemoryFile>();

  UserKey a{'a'};
  UserKey b{'b'};
  UserKey c{'c'};
  Value v1{1};
  Value v2{2};
  Value v3{3};

  {
    // file must contain serialized sstable after this block
    auto builder = factory->NewFileBuilder(file);

    builder->Add(InternalKey{.user_key = a, .sequence_number = 5, .type = ValueType::kValue}, v3);
    builder->Add(InternalKey{.user_key = a, .sequence_number = 2, .type = ValueType::kDeletion}, {});
    builder->Add(InternalKey{.user_key = a, .sequence_number = 1, .type = ValueType::kValue}, v1);
    builder->Add(InternalKey{.user_key = b, .sequence_number = 6, .type = ValueType::kDeletion}, {});
    builder->Add(InternalKey{.user_key = b, .sequence_number = 4, .type = ValueType::kValue}, v2);
    builder->Finish();
  }

  auto sstable = factory->FromFile(file);

  {
    Value value;
    ISSTableReader::GetKind result_type = sstable->Get(a, &value);

    EXPECT_EQ(result_type, ISSTableReader::GetKind::kFound);
    EXPECT_EQ(value, v3);
  }
  {
    Value value;
    ISSTableReader::GetKind result_type = sstable->Get(b, &value);

    EXPECT_EQ(result_type, ISSTableReader::GetKind::kDeletion);
  }
  {
    Value value;
    ISSTableReader::GetKind result_type = sstable->Get(c, &value);

    EXPECT_EQ(result_type, ISSTableReader::GetKind::kNotFound);
  }
}

UserKey GenerateRandomKey(std::mt19937& rng, int min_len = 7, int max_len = 11) {
  std::uniform_int_distribution<int> len_dist(min_len, max_len);
  std::uniform_int_distribution<uint8_t> byte_dist(0, 255);

  int length = len_dist(rng);
  UserKey key;
  key.reserve(length);
  for (int i = 0; i < length; i++) {
    key.push_back(byte_dist(rng));
  }
  return key;
}

// Builds a table of `num_keys` distinct random keys (sorted); every key has one version with sequence = index.
std::vector<std::pair<UserKey, Value>> BuildRandomTable(ISSTableSerializer& factory, std::shared_ptr<db::IFile> file,
                                                        int num_keys, uint32_t seed = 42) {
  std::mt19937 rng(seed);
  std::set<UserKey> keys;
  std::vector<std::pair<UserKey, Value>> key_values;
  while (static_cast<int>(keys.size()) < num_keys) {
    UserKey key = GenerateRandomKey(rng);
    if (keys.insert(key).second) {
      key_values.emplace_back(std::move(key), GenerateRandomKey(rng));
    }
  }
  std::sort(key_values.begin(), key_values.end());

  auto builder = factory.NewFileBuilder(file);
  for (int i = 0; i < num_keys; ++i) {
    builder->Add(InternalKey{.user_key = key_values[i].first, .sequence_number = static_cast<uint64_t>(i + 1)},
                 key_values[i].second);
  }
  builder->Finish();
  return key_values;
}

TEST(SSTable, ReaderUsesSmallReads) {
  auto memory_file = std::make_shared<db::MemoryFile>();
  auto tracking_file = std::make_shared<db::CountingFile>(memory_file);

  auto ff = MakeSSTableFileFactory();
  auto key_values = BuildRandomTable(*ff, tracking_file, 100'000);

  tracking_file->ResetCounters();

  auto reader = ff->FromFile(tracking_file);

  Value out;
  ASSERT_EQ(reader->Get(key_values.at(2101).first, &out), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, key_values.at(2101).second);

  // Opening a large table and doing a point lookup must not load the whole table.
  // Allow logarithmically many small reads for binary search through the offset index.
  EXPECT_LT(tracking_file->BytesRead(), 300 * 1024);
  EXPECT_LE(tracking_file->reads.size(), 100u);

  // A second lookup must also avoid scanning or loading the whole table.
  tracking_file->ResetCounters();
  ASSERT_EQ(reader->Get(key_values.at(77'777).first, &out), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, key_values.at(77'777).second);
  EXPECT_LE(tracking_file->reads.size(), 100u);
  EXPECT_LT(tracking_file->BytesRead(), 3 * 4096);
}

TEST(SSTable, ScanAllEntries) {
  auto memory_file = std::make_shared<db::MemoryFile>();
  auto ff = MakeSSTableFileFactory();
  auto key_values = BuildRandomTable(*ff, memory_file, 5000);

  auto reader = MakeSSTableFileFactory()->FromFile(memory_file);
  auto scan = reader->MakeScan();
  for (size_t i = 0; i < key_values.size(); ++i) {
    auto entry = scan->Next();
    ASSERT_TRUE(entry.has_value()) << i;
    ASSERT_EQ(entry->first.user_key, key_values[i].first) << i;
    ASSERT_EQ(entry->second, key_values[i].second) << i;
  }
  EXPECT_FALSE(scan->Next().has_value());
}

TEST(SSTable, ScanFromSeeksWithoutScanningPrefix) {
  auto memory_file = std::make_shared<db::MemoryFile>();
  auto tracking_file = std::make_shared<db::CountingFile>(memory_file);
  auto ff = MakeSSTableFileFactory();
  auto key_values = BuildRandomTable(*ff, tracking_file, 50'000);
  auto reader = ff->FromFile(tracking_file);

  // Start strictly between two keys, exactly at a key and before the first / after the last key.
  UserKey between = key_values[30'000].first;
  between.push_back(0);
  struct Case {
    UserKey start;
    size_t expected_first;
  };
  std::vector<Case> cases{{key_values[30'000].first, 30'000}, {between, 30'001}, {UserKey{}, 0}};
  for (const auto& [start, expected_first] : cases) {
    tracking_file->ResetCounters();
    auto scan = reader->MakeScanFrom(start);
    auto entry = scan->Next();
    ASSERT_TRUE(entry.has_value());
    EXPECT_EQ(entry->first.user_key, key_values[expected_first].first);
    EXPECT_LE(tracking_file->reads.size(), 100u);
    EXPECT_LT(tracking_file->BytesRead(), 12 * 1024);
    size_t count = 1;
    while (scan->Next().has_value()) {
      ++count;
    }
    EXPECT_EQ(count, key_values.size() - expected_first);
  }

  UserKey after_last = key_values.back().first;
  after_last.push_back(0);
  EXPECT_FALSE(reader->MakeScanFrom(after_last)->Next().has_value());
}

TEST(SSTable, EmptyTable) {
  auto file = std::make_shared<db::MemoryFile>();
  auto ff = MakeSSTableFileFactory();
  ff->NewFileBuilder(file)->Finish();

  auto reader = ff->FromFile(file);
  Value out;
  EXPECT_EQ(reader->Get(UserKey{1}, &out), ISSTableReader::GetKind::kNotFound);
  EXPECT_FALSE(reader->MakeScan()->Next().has_value());
  EXPECT_FALSE(reader->MakeScanFrom(UserKey{1})->Next().has_value());
}

TEST(SSTable, ManyVersionsOfOneKey) {
  auto file = std::make_shared<db::MemoryFile>();
  auto ff = MakeSSTableFileFactory();
  const UserKey key{'k'};
  {
    auto builder = ff->NewFileBuilder(file);
    builder->Add(InternalKey{.user_key = UserKey{'a'}, .sequence_number = 1}, Value{0});
    for (uint64_t seq = 100; seq >= 1; --seq) {
      builder->Add(InternalKey{.user_key = key, .sequence_number = seq}, Value{static_cast<uint8_t>(seq)});
    }
    builder->Add(InternalKey{.user_key = UserKey{'z'}, .sequence_number = 1}, Value{0});
    builder->Finish();
  }

  auto reader = ff->FromFile(file);
  for (uint64_t seq : {1, 2, 17, 50, 99, 100}) {
    Value out;
    ASSERT_EQ(reader->Get(key, &out, seq), ISSTableReader::GetKind::kFound) << seq;
    EXPECT_EQ(out, Value{static_cast<uint8_t>(seq)}) << seq;
  }
  Value out;
  EXPECT_EQ(reader->Get(key, &out), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, Value{100});
  auto scan = reader->MakeScanFrom(key);
  auto first = scan->Next();
  ASSERT_TRUE(first.has_value());
  EXPECT_EQ(first->first.user_key, key);
  EXPECT_EQ(first->first.sequence_number, 100u);
  EXPECT_EQ(reader->Get(UserKey{'b'}, &out), ISSTableReader::GetKind::kNotFound);
}

TEST(SSTable, GetWithSequenceNumber) {
  auto factory = MakeSSTableFileFactory();

  auto file = std::make_shared<db::MemoryFile>();

  UserKey k{1, 2, 3};
  Value v1{10};
  Value v2{20};
  Value v3{30};
  Value out;

  {
    auto builder = factory->NewFileBuilder(file);

    builder->Add(InternalKey{.user_key = k, .sequence_number = 7, .type = ValueType::kValue}, v3);
    builder->Add(InternalKey{.user_key = k, .sequence_number = 5, .type = ValueType::kDeletion}, {});
    builder->Add(InternalKey{.user_key = k, .sequence_number = 3, .type = ValueType::kValue}, v2);
    builder->Add(InternalKey{.user_key = k, .sequence_number = 1, .type = ValueType::kValue}, v1);
    builder->Finish();
  }

  auto sstable = factory->FromFile(file);

  EXPECT_EQ(sstable->Get(k, &out, 0), ISSTableReader::GetKind::kNotFound);
  EXPECT_EQ(out, Value{});

  EXPECT_EQ(sstable->Get(k, &out, 1), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, v1);

  EXPECT_EQ(sstable->Get(k, &out, 2), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, v1);

  EXPECT_EQ(sstable->Get(k, &out, 3), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, v2);

  EXPECT_EQ(sstable->Get(k, &out, 4), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, v2);

  EXPECT_EQ(sstable->Get(k, &out, 5), ISSTableReader::GetKind::kDeletion);
  EXPECT_EQ(out, Value{});

  EXPECT_EQ(sstable->Get(k, &out, 6), ISSTableReader::GetKind::kDeletion);
  EXPECT_EQ(out, Value{});

  EXPECT_EQ(sstable->Get(k, &out, 7), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, v3);

  EXPECT_EQ(sstable->Get(k, &out), ISSTableReader::GetKind::kFound);
  EXPECT_EQ(out, v3);
}

}  // namespace
}  // namespace db::lsm
