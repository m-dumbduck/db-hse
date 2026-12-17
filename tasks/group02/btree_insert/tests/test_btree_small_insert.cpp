#include <cstdint>
#include <memory>
#include <string>
#include <utility>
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

TEST(SmallBTree, InsertOnly) {
  SmallTree tree = MakeSmallTree();

  for (uint64_t i = 0; i < tree.tuples.size(); ++i) {
    const auto& tuple = tree.tuples[i];
    const auto& key_tuple = tree.key_tuples[i];
    auto result = tree.btree->FindEqual(key_tuple);
    ASSERT_TRUE(result.has_value()) << "Failed to find tuple with value " << DatumLoadInt64(key_tuple.values[0]);
    ASSERT_EQ(tuple.values, result->values);
    ASSERT_EQ(tuple.is_null.Bytes(), result->is_null.Bytes());
  }

  ASSERT_FALSE(tree.btree->FindEqual(Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)}).has_value());
}

TEST(SmallBTree, FindEqualOnEmptyTree) {
  SmallTree tree = MakeEmptySmallTree();
  ASSERT_FALSE(tree.btree->FindEqual(Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)}).has_value());
}

TEST(SmallBTree, AlreadyInitialized) {
  SmallTree tree = MakeEmptySmallTree();
  constexpr uint64_t kKeyColumns = 1;

  std::vector<Tuple> key_tuples;
  std::vector<Tuple> tuples;
  std::vector<int64_t> values = {5, 2, 8, 1, 9, 3, 7, 0, 4, 6};

  auto btree = tree.btree;
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val), DatumStoreString("str" + std::to_string(val))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    key_tuples.emplace_back(ExtractKeyColumns(tuple, kKeyColumns));
    btree->Insert(tuple);

    btree = MakeBTree(tree.frame_provider, tree.schema, tree.comparator);
  }

  for (uint64_t i = 0; i < tuples.size(); ++i) {
    const auto& tuple = tuples[i];
    const auto& key_tuple = key_tuples[i];
    auto result = btree->FindEqual(key_tuple);
    ASSERT_TRUE(result.has_value()) << "Failed to find tuple with value " << DatumLoadInt64(key_tuple.values[0]);
    ASSERT_EQ(tuple.values, result->values);
    ASSERT_EQ(tuple.is_null.Bytes(), result->is_null.Bytes());

    btree = MakeBTree(tree.frame_provider, tree.schema, tree.comparator);
  }
}

TEST(SmallBTree, StringKeyTest) {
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

  for (const std::string& key : keys) {
    auto result = btree->FindEqual(Tuple{.values = {DatumStoreString(key)}, .is_null = Bitmask(1)});
    ASSERT_TRUE(result.has_value()) << "Failed to find key " << key;
    ASSERT_EQ(DatumLoadString(result->values[0]), key);
  }
  ASSERT_FALSE(btree->FindEqual(Tuple{.values = {DatumStoreString("ant")}, .is_null = Bitmask(1)}).has_value());
}

TEST(SmallBTree, MultipleKeyColumnsTest) {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(4096);
  auto schema =
      std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString, type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(std::vector<std::shared_ptr<IDatumComparator>>{
      std::make_shared<StringComparator>(), std::make_shared<Int64Comparator>()});

  auto btree = MakeBTree(frame_provider, schema, comparator);

  std::vector<std::pair<std::string, int64_t>> key_pairs = {
      {"apple", 1}, {"apple", 2}, {"banana", 1}, {"banana", 2}, {"cat", 1}};

  for (const auto& [str_key, int_key] : key_pairs) {
    Tuple tuple{.values = {DatumStoreString(str_key), DatumStoreInt64(int_key), DatumStoreString("value")},
                .is_null = Bitmask(3)};
    btree->Insert(tuple);
  }

  Tuple search_tuple{.values = {DatumStoreString("banana"), DatumStoreInt64(1)}, .is_null = Bitmask(2)};
  auto result = btree->FindEqual(search_tuple);
  ASSERT_TRUE(result.has_value());
  ASSERT_EQ(DatumLoadString(result->values[0]), "banana");
  ASSERT_EQ(DatumLoadInt64(result->values[1]), 1);
}

}  // namespace

}  // namespace db
