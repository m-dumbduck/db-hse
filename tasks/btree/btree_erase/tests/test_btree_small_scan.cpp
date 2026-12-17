#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "db/access/btree/btree.h"
#include "db/access/btree/frame_manager.h"
#include "db/common/comparator.h"
#include "db/common/stream.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"
#include "tests/utils/btree.h"

namespace db {

namespace {

std::vector<int64_t> ReadStreamCompletely(std::shared_ptr<IStream<Tuple>> stream) {
  std::vector<int64_t> scanned_values;

  std::optional<Tuple> tuple;
  while ((tuple = stream->Next())) {
    scanned_values.push_back(DatumLoadInt64(tuple->values[0]));
  }

  return scanned_values;
}

TEST(SmallBTree, FindNeighboursAndMinMax) {
  SmallTree tree = MakeSmallTree();
  const auto& key_tuples = tree.key_tuples;

  auto greater_result = tree.btree->FindGreater(key_tuples[0]);
  ASSERT_TRUE(greater_result.has_value());
  ASSERT_EQ(greater_result->values.size(), 2);
  ASSERT_EQ(DatumLoadInt64(greater_result->values[0]), 6);
  ASSERT_EQ(DatumLoadString(greater_result->values[1]), "str6");

  auto less_result = tree.btree->FindLess(key_tuples[0]);
  ASSERT_TRUE(less_result.has_value());
  ASSERT_EQ(less_result->values.size(), 2);
  ASSERT_EQ(DatumLoadInt64(less_result->values[0]), 4);
  ASSERT_EQ(DatumLoadString(less_result->values[1]), "str4");

  ASSERT_FALSE(tree.btree->FindGreater(key_tuples[4]).has_value());

  ASSERT_FALSE(tree.btree->FindLess(key_tuples[7]).has_value());

  auto min_result = tree.btree->Min();
  ASSERT_TRUE(min_result.has_value());
  ASSERT_EQ(min_result->values.size(), 2);
  ASSERT_EQ(DatumLoadInt64(min_result->values[0]), 0);
  ASSERT_EQ(DatumLoadString(min_result->values[1]), "str0");

  auto max_result = tree.btree->Max();
  ASSERT_TRUE(max_result.has_value());
  ASSERT_EQ(max_result->values.size(), 2);
  ASSERT_EQ(DatumLoadInt64(max_result->values[0]), 9);
  ASSERT_EQ(DatumLoadString(max_result->values[1]), "str9");
}

TEST(SmallBTree, ScanTest) {
  SmallTree tree = MakeSmallTree();

  {
    auto stream = tree.btree->MakeForwardScan(std::nullopt);
    std::vector<int64_t> expected_order = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    ASSERT_EQ(ReadStreamCompletely(stream), expected_order);
  }

  {
    auto stream = tree.btree->MakeBackwardScan(std::nullopt);
    std::vector<int64_t> expected_order = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
    ASSERT_EQ(ReadStreamCompletely(stream), expected_order);
  }

  {
    auto stream = tree.btree->MakeForwardScan(Tuple{.values = {DatumStoreInt64(5)}, .is_null = Bitmask(1)});
    std::vector<int64_t> expected_order = {5, 6, 7, 8, 9};
    ASSERT_EQ(ReadStreamCompletely(stream), expected_order);
  }

  {
    auto stream = tree.btree->MakeBackwardScan(Tuple{.values = {DatumStoreInt64(5)}, .is_null = Bitmask(1)});
    std::vector<int64_t> expected_order = {5, 4, 3, 2, 1, 0};
    ASSERT_EQ(ReadStreamCompletely(stream), expected_order);
  }
}

TEST(SmallBTree, EmptyTreeOperationsTest) {
  SmallTree tree = MakeEmptySmallTree();

  Tuple search_tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)};

  ASSERT_FALSE(tree.btree->FindGreater(search_tuple).has_value());
  ASSERT_FALSE(tree.btree->FindLess(search_tuple).has_value());
  ASSERT_FALSE(tree.btree->Min().has_value());
  ASSERT_FALSE(tree.btree->Max().has_value());

  auto forward_stream = tree.btree->MakeForwardScan(std::nullopt);
  ASSERT_FALSE(forward_stream->Next().has_value());

  auto backward_stream = tree.btree->MakeBackwardScan(std::nullopt);
  ASSERT_FALSE(backward_stream->Next().has_value());
}

TEST(SmallBTree, StringKeyMinMax) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(4096);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString, type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<StringComparator>()});

  auto btree = MakeBTree(frame_provider, schema, comparator);

  std::vector<std::string> keys = {"zebra", "apple", "banana", "cat", "dog"};
  for (const std::string& key : keys) {
    Tuple tuple{.values = {DatumStoreString(key), DatumStoreInt64(42)}, .is_null = Bitmask(2)};
    btree->Insert(tuple);
  }

  auto min_result = btree->Min();
  ASSERT_TRUE(min_result.has_value());
  ASSERT_EQ(DatumLoadString(min_result->values[0]), "apple");

  auto max_result = btree->Max();
  ASSERT_TRUE(max_result.has_value());
  ASSERT_EQ(DatumLoadString(max_result->values[0]), "zebra");
}

}  // namespace

}  // namespace db
