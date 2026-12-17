#include <cstdint>

#include "db/access/btree/btree.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "gtest/gtest.h"
#include "tests/utils/btree.h"

namespace db {

namespace {

TEST(SmallBTree, RemoveTest) {
  SmallTree tree = MakeSmallTree();
  const auto& key_tuples = tree.key_tuples;

  bool removed = tree.btree->Remove(key_tuples[2]);
  ASSERT_TRUE(removed);

  auto result = tree.btree->FindEqual(key_tuples[2]);
  ASSERT_FALSE(result.has_value());

  Tuple non_existent{.values = {DatumStoreInt64(999)}, .is_null = Bitmask(1)};
  bool not_removed = tree.btree->Remove(non_existent);
  ASSERT_FALSE(not_removed);

  auto greater_result = tree.btree->FindGreater(key_tuples[6]);
  ASSERT_TRUE(greater_result.has_value());
  ASSERT_EQ(greater_result->values.size(), 2);
  ASSERT_EQ(DatumLoadInt64(greater_result->values[0]), 9);
  ASSERT_EQ(DatumLoadString(greater_result->values[1]), "str9");

  auto less_result = tree.btree->FindLess(key_tuples[4]);
  ASSERT_TRUE(less_result.has_value());
  ASSERT_EQ(less_result->values.size(), 2);
  ASSERT_EQ(DatumLoadInt64(less_result->values[0]), 7);
  ASSERT_EQ(DatumLoadString(less_result->values[1]), "str7");
}

TEST(SmallBTree, RemoveFromEmptyTree) {
  SmallTree tree = MakeEmptySmallTree();
  ASSERT_FALSE(tree.btree->Remove(Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)}));
}

}  // namespace

}  // namespace db
