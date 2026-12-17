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

TEST(BTree, RemoveAllTest) {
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
  std::mt19937 rnd(42);
  std::shuffle(values.begin(), values.end(), rnd);

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));
    btree->Insert(tuple);
  }

  for (uint64_t i = 0; i < tuples.size(); ++i) {
    auto result = btree->FindEqual(key_tuples[i]);
    ASSERT_TRUE(result.has_value()) << "Failed to find tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
  }

  std::vector<int64_t> removed_values;
  std::vector<int64_t> remaining_values;

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 2 == 0) {
      bool removed = btree->Remove(key_tuples[i]);
      ASSERT_TRUE(removed) << "Failed to remove tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
      removed_values.push_back(DatumLoadInt64(key_tuples[i].values[0]));
    } else {
      remaining_values.push_back(DatumLoadInt64(key_tuples[i].values[0]));
    }
  }

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 2 == 0) {
      auto result = btree->FindEqual(key_tuples[i]);
      ASSERT_FALSE(result.has_value()) << "Found removed tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
    }
  }

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 2 == 1) {
      auto result = btree->FindEqual(key_tuples[i]);
      ASSERT_TRUE(result.has_value()) << "Failed to find remaining tuple with value "
                                      << DatumLoadInt64(key_tuples[i].values[0]);
    }
  }

  {
    auto stream = btree->MakeForwardScan(std::nullopt);
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::sort(remaining_values.begin(), remaining_values.end());
    ASSERT_EQ(scanned_values, remaining_values);
  }

  {
    auto stream = btree->MakeBackwardScan(std::nullopt);
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::sort(remaining_values.begin(), remaining_values.end());
    std::reverse(remaining_values.begin(), remaining_values.end());
    ASSERT_EQ(scanned_values, remaining_values);
  }

  auto min_result = btree->Min();
  ASSERT_TRUE(min_result.has_value());
  ASSERT_EQ(DatumLoadInt64(min_result->values[0]), *std::min_element(remaining_values.begin(), remaining_values.end()));

  auto max_result = btree->Max();
  ASSERT_TRUE(max_result.has_value());
  ASSERT_EQ(DatumLoadInt64(max_result->values[0]), *std::max_element(remaining_values.begin(), remaining_values.end()));

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 2 == 1) {
      bool removed = btree->Remove(key_tuples[i]);
      ASSERT_TRUE(removed) << "Failed to remove remaining tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
    }
  }

  min_result = btree->Min();
  ASSERT_FALSE(min_result.has_value());

  max_result = btree->Max();
  ASSERT_FALSE(max_result.has_value());

  {
    auto stream = btree->MakeForwardScan(std::nullopt);
    std::optional<Tuple> tuple = stream->Next();
    ASSERT_FALSE(tuple.has_value());
  }

  {
    auto stream = btree->MakeBackwardScan(std::nullopt);
    std::optional<Tuple> tuple = stream->Next();
    ASSERT_FALSE(tuple.has_value());
  }

  for (uint64_t i = 0; i < tuples.size(); ++i) {
    auto result = btree->FindEqual(key_tuples[i]);
    ASSERT_FALSE(result.has_value()) << "Found tuple after all removals: " << DatumLoadInt64(key_tuples[i].values[0]);
  }

  ASSERT_LE(frame_provider->FrameCount(), 10);
}

TEST(BTree, RemoveALotTest) {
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
  std::mt19937 rnd(42);
  std::shuffle(values.begin(), values.end(), rnd);

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));
    btree->Insert(tuple);
  }

  for (uint64_t i = 0; i < tuples.size(); ++i) {
    auto result = btree->FindEqual(key_tuples[i]);
    ASSERT_TRUE(result.has_value()) << "Failed to find tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
  }

  uint32_t frame_count_before_deletes = frame_provider->FrameCount();

  std::vector<int64_t> removed_values;
  std::vector<int64_t> remaining_values;

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 7 != 0) {
      bool removed = btree->Remove(key_tuples[i]);
      ASSERT_TRUE(removed) << "Failed to remove tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
      removed_values.push_back(DatumLoadInt64(key_tuples[i].values[0]));
    } else {
      remaining_values.push_back(DatumLoadInt64(key_tuples[i].values[0]));
    }
  }

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 7 != 0) {
      auto result = btree->FindEqual(key_tuples[i]);
      ASSERT_FALSE(result.has_value()) << "Found removed tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
    }
  }

  for (int i = 0; i < kNumTuples; ++i) {
    if (i % 7 == 0) {
      auto result = btree->FindEqual(key_tuples[i]);
      ASSERT_TRUE(result.has_value()) << "Failed to find remaining tuple with value "
                                      << DatumLoadInt64(key_tuples[i].values[0]);
    }
  }

  {
    auto stream = btree->MakeForwardScan(std::nullopt);
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::sort(remaining_values.begin(), remaining_values.end());
    ASSERT_EQ(scanned_values, remaining_values);
  }

  {
    auto stream = btree->MakeBackwardScan(std::nullopt);
    std::vector<int64_t> scanned_values;

    std::optional<Tuple> tuple;
    while ((tuple = stream->Next())) {
      scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
    }

    std::sort(remaining_values.begin(), remaining_values.end());
    std::reverse(remaining_values.begin(), remaining_values.end());
    ASSERT_EQ(scanned_values, remaining_values);
  }

  auto min_result = btree->Min();
  ASSERT_TRUE(min_result.has_value());
  ASSERT_EQ(DatumLoadInt64(min_result->values[0]), *std::min_element(remaining_values.begin(), remaining_values.end()));

  auto max_result = btree->Max();
  ASSERT_TRUE(max_result.has_value());
  ASSERT_EQ(DatumLoadInt64(max_result->values[0]), *std::max_element(remaining_values.begin(), remaining_values.end()));

  uint32_t frame_count_after_deletes = frame_provider->FrameCount();

  ASSERT_LE(frame_count_after_deletes * 2, frame_count_before_deletes)
      << "Pages with a small number of tuples should be merged";
}

TEST(BTree, RemoveAndReinsertTest) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(256);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  constexpr uint64_t kKeyColumns = 1;

  auto btree = MakeBTree(frame_provider, schema, comparator);

  constexpr int kNumTuples = 500;
  std::vector<Tuple> key_tuples;
  std::vector<Tuple> tuples;

  std::vector<int> values(kNumTuples);
  std::iota(values.begin(), values.end(), 0);
  std::mt19937 rnd(123);
  std::shuffle(values.begin(), values.end(), rnd);

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));
    btree->Insert(tuple);
  }

  for (uint64_t i = 0; i < tuples.size(); ++i) {
    bool removed = btree->Remove(key_tuples[i]);
    ASSERT_TRUE(removed) << "Failed to remove tuple with value " << DatumLoadInt64(key_tuples[i].values[0]);
  }

  auto min_result = btree->Min();
  ASSERT_FALSE(min_result.has_value());

  std::shuffle(values.begin(), values.end(), rnd);
  for (int i = 0; i < kNumTuples; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(values[i]), DatumStoreString("new_str" + std::to_string(values[i]))},
                .is_null = Bitmask(2)};
    btree->Insert(tuple);
  }

  for (int i = 0; i < kNumTuples; ++i) {
    Tuple search_tuple{.values = {DatumStoreInt64(values[i])}, .is_null = Bitmask(1)};
    auto result = btree->FindEqual(search_tuple);
    ASSERT_TRUE(result.has_value()) << "Failed to find reinserted tuple with value " << values[i];
    ASSERT_EQ(result->values.size(), 2);
    ASSERT_EQ(DatumLoadString(result->values[1]), "new_str" + std::to_string(values[i]));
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
}

}  // namespace

}  // namespace db
