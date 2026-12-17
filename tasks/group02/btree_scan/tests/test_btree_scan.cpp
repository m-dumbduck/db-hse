#include <algorithm>
#include <cstdint>
#include <memory>
#include <numeric>
#include <random>
#include <vector>

#include "db/access/btree/btree.h"
#include "db/access/btree/frame_manager.h"
#include "db/common/comparator.h"
#include "db/storage/buffer_pool.h"
#include "db/storage/file.h"
#include "db/storage/memory_file.h"
#include "db/storage/multiplexed_frame_provider.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"
#include "tests/utils/btree.h"
#include "tests/utils/tuple.h"

namespace db {

namespace {

TEST(BTree, ScanConstructionReusesLocatedLeaf) {
  auto storage = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto frame_provider = std::make_shared<CountingFrameProvider>(storage);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  auto btree = MakeBTree(frame_provider, schema, comparator);
  Tuple tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)};
  btree->Insert(tuple);

  uint64_t queries_before_scan = frame_provider->QueryCount();
  auto forward = btree->MakeForwardScan(tuple);
  EXPECT_EQ(frame_provider->QueryCount() - queries_before_scan, 1);
  ASSERT_TRUE(forward->Next().has_value());
  EXPECT_EQ(frame_provider->QueryCount() - queries_before_scan, 1);

  queries_before_scan = frame_provider->QueryCount();
  auto backward = btree->MakeBackwardScan(tuple);
  EXPECT_EQ(frame_provider->QueryCount() - queries_before_scan, 1);
  ASSERT_TRUE(backward->Next().has_value());
  EXPECT_EQ(frame_provider->QueryCount() - queries_before_scan, 1);
}

TEST(BTree, ForwardScanUsesLowerBoundForMissingKeys) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  auto btree = MakeBTree(frame_provider, schema, comparator);

  std::vector<int64_t> values;
  for (int64_t value = 0; value < 200; value += 2) {
    values.push_back(value);
    btree->Insert(Tuple{.values = {DatumStoreInt64(value)}, .is_null = Bitmask(1)});
  }

  for (int64_t bound : {1, 55, 101, 199, 200}) {
    auto stream = btree->MakeForwardScan(Tuple{.values = {DatumStoreInt64(bound)}, .is_null = Bitmask(1)});
    std::vector<int64_t> scanned_values;
    while (auto tuple = stream->Next()) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    const auto first = std::lower_bound(values.begin(), values.end(), bound);
    const std::vector<int64_t> expected(first, values.end());
    EXPECT_EQ(scanned_values, expected) << "lower bound " << bound;
  }
}

TEST(BTree, LargeScan) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  constexpr uint64_t kKeyColumns = 1;

  auto btree = MakeBTree(frame_provider, schema, comparator);

  constexpr int kNumTuples = 1000;
  std::vector<Tuple> key_tuples;
  std::vector<Tuple> tuples;

  std::vector<int> values(kNumTuples);
  std::iota(values.begin(), values.end(), 0);
  std::mt19937 rnd(2101);
  std::shuffle(values.begin(), values.end(), rnd);

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));

    btree->Insert(tuple);
  }

  {
    auto stream = btree->MakeForwardScan(std::nullopt);
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::vector<int64_t> expected_order(kNumTuples);
    std::iota(expected_order.begin(), expected_order.end(), 0);
    ASSERT_EQ(scanned_values, expected_order);
  }

  {
    auto stream = btree->MakeBackwardScan(std::nullopt);
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::vector<int64_t> expected_order(kNumTuples);
    std::iota(expected_order.begin(), expected_order.end(), 0);
    std::reverse(expected_order.begin(), expected_order.end());
    ASSERT_EQ(scanned_values, expected_order);
  }

  constexpr uint32_t kFirstTupleValue = 246;

  {
    auto stream = btree->MakeForwardScan(Tuple{.values = {DatumStoreInt64(kFirstTupleValue)}, .is_null = Bitmask(1)});
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::vector<int64_t> expected_order(kNumTuples - kFirstTupleValue);
    std::iota(expected_order.begin(), expected_order.end(), kFirstTupleValue);
    ASSERT_EQ(scanned_values, expected_order);
  }

  {
    auto stream = btree->MakeBackwardScan(Tuple{.values = {DatumStoreInt64(kFirstTupleValue)}, .is_null = Bitmask(1)});
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::vector<int64_t> expected_order(kFirstTupleValue + 1);
    std::iota(expected_order.begin(), expected_order.end(), 0);
    std::reverse(expected_order.begin(), expected_order.end());
    ASSERT_EQ(scanned_values, expected_order);
  }
}

TEST(BTree, DiskBackedScanAcrossSplitLeaves) {
  auto file = std::make_shared<SlicedFile>(256, std::make_shared<MemoryFile>());
  auto dispatcher = std::make_shared<MultiplexedFrameProvider>();
  auto pool = MakeBufferPool(dispatcher, /*entries_limit=*/8);
  auto frame_provider = std::make_shared<BTreeDiskFrameProvider>(file, dispatcher, pool, /*namespace_id=*/0);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  auto btree = MakeBTree(frame_provider, schema, comparator);

  constexpr int kNumTuples = 200;
  for (int i = 0; i < kNumTuples; ++i) {
    btree->Insert(Tuple{.values = {DatumStoreInt64(i), DatumStoreString("value")}, .is_null = Bitmask(2)});
  }

  std::vector<int64_t> scanned_values;
  auto scan = btree->MakeForwardScan(std::nullopt);
  while (std::optional<Tuple> tuple = scan->Next()) {
    scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
  }

  std::vector<int64_t> expected(kNumTuples);
  std::iota(expected.begin(), expected.end(), 0);
  EXPECT_EQ(scanned_values, expected);
}

TEST(BTree, DiskFramesShareIdentity) {
  auto file = std::make_shared<SlicedFile>(256, std::make_shared<MemoryFile>());
  auto dispatcher = std::make_shared<MultiplexedFrameProvider>();
  auto pool = MakeBufferPool(dispatcher, /*entries_limit=*/1);
  BTreeDiskFrameProvider frames(file, dispatcher, pool, /*namespace_id=*/0);
  frames.CreateFrame();

  std::shared_ptr<IFrame> first = frames.GetFrame(0);
  std::shared_ptr<IFrame> second = frames.GetFrame(0);

  EXPECT_EQ(first, second);
  first->Data()[0] = 42;
  first->MarkDirty();
  EXPECT_EQ(second->Data()[0], 42);
}

TEST(BTree, LargeMinMax) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  constexpr uint64_t kKeyColumns = 1;

  auto counting_frame_provider = std::make_shared<CountingFrameProvider>(frame_provider);
  auto btree = MakeBTree(counting_frame_provider, schema, comparator);

  constexpr int kNumTuples = 1000;
  std::vector<Tuple> key_tuples;
  std::vector<Tuple> tuples;

  std::vector<int> values(kNumTuples);
  std::iota(values.begin(), values.end(), 0);
  std::mt19937 rnd(2101);
  std::shuffle(values.begin(), values.end(), rnd);

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));

    btree->Insert(tuple);
  }

  counting_frame_provider = std::make_shared<CountingFrameProvider>(frame_provider);
  btree = MakeBTree(counting_frame_provider, schema, comparator);

  auto min_result = btree->Min();
  ASSERT_TRUE(min_result.has_value());
  ASSERT_EQ(DatumLoadInt64(min_result->values[0]), 0);

  ASSERT_LE(counting_frame_provider->QueryCount(), 10);

  counting_frame_provider = std::make_shared<CountingFrameProvider>(frame_provider);
  btree = MakeBTree(counting_frame_provider, schema, comparator);

  auto max_result = btree->Max();
  ASSERT_TRUE(max_result.has_value());
  ASSERT_EQ(DatumLoadInt64(max_result->values[0]), kNumTuples - 1);

  ASSERT_LE(counting_frame_provider->QueryCount(), 10);
}

}  // namespace

}  // namespace db
