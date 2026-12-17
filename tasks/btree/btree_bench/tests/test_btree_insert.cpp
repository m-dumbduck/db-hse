#include <algorithm>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

#include "db/access/btree/btree.h"
#include "db/access/btree/frame_manager.h"
#include "db/common/comparator.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"
#include "tests/utils/btree.h"
#include "tests/utils/tuple.h"

namespace db {

namespace {

TEST(BTree, LargeInsertTestForward) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  constexpr uint64_t kKeyColumns = 1;

  auto btree = MakeBTree(frame_provider, schema, comparator);

  constexpr int kNumTuples = 1000;
  std::vector<Tuple> key_tuples;
  std::vector<Tuple> tuples;

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString("str" + std::to_string(i))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));

    btree->Insert(tuple);
  }

  for (int i = 0; i < kNumTuples; ++i) {
    std::optional<Tuple> result = btree->FindEqual(Tuple{.values = {DatumStoreInt64(i)}, .is_null = Bitmask(1)});
    ASSERT_TRUE(result.has_value()) << "i = " << i;
    ASSERT_EQ(DatumLoadInt64(result->values[0]), i) << "i = " << i;
  }
}

TEST(BTree, LargeInsertTestBackward) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  constexpr uint64_t kKeyColumns = 1;

  auto btree = MakeBTree(frame_provider, schema, comparator);

  constexpr int kNumTuples = 1000;
  std::vector<Tuple> key_tuples;
  std::vector<Tuple> tuples;

  for (int i = kNumTuples - 1; i >= 0; --i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString("str" + std::to_string(i))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));

    btree->Insert(tuple);
  }

  for (int i = 0; i < kNumTuples; ++i) {
    std::optional<Tuple> result = btree->FindEqual(Tuple{.values = {DatumStoreInt64(i)}, .is_null = Bitmask(1)});
    ASSERT_TRUE(result.has_value()) << "i = " << i;
    ASSERT_EQ(DatumLoadInt64(result->values[0]), i) << "i = " << i;
  }
}

TEST(BTree, LargeInsertTestRandom) {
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
    bool recreate_btree = rnd() % 100 == 0;
    if (recreate_btree) {
      counting_frame_provider = std::make_shared<CountingFrameProvider>(frame_provider);
      btree = MakeBTree(counting_frame_provider, schema, comparator);
    }
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));

    btree->Insert(tuple);

    if (recreate_btree) {
      ASSERT_LE(counting_frame_provider->QueryCount(), 10);
    }
  }

  for (int i = 0; i < kNumTuples; ++i) {
    bool recreate_btree = rnd() % 100 == 0;
    if (recreate_btree) {
      counting_frame_provider = std::make_shared<CountingFrameProvider>(frame_provider);
      btree = MakeBTree(counting_frame_provider, schema, comparator);
    }

    std::optional<Tuple> result =
        btree->FindEqual(Tuple{.values = {DatumStoreInt64(values[i])}, .is_null = Bitmask(1)});
    ASSERT_TRUE(result.has_value()) << "i = " << i;
    ASSERT_EQ(DatumLoadInt64(result->values[0]), values[i]) << "i = " << i;

    if (recreate_btree) {
      ASSERT_LE(counting_frame_provider->QueryCount(), 10);
    }
  }
}

}  // namespace

}  // namespace db
