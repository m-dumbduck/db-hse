#include <algorithm>

#include "db/common/stream.h"
#include "db/execution/node.h"
#include "db/plan/node.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"
#include "tests/utils/execution.h"

namespace db {

TEST(ExecutionScan, Simple) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64},
                                                                 Field{.name = "b", .type = type_id::kInt64},
                                                                 Field{.name = "c", .type = type_id::kString}});

  auto plan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2), DatumStoreString("c")}, .is_null = Bitmask(3)}};

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected = table_tuples;

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionScan, Projection) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64},
                                                                 Field{.name = "b", .type = type_id::kInt64},
                                                                 Field{.name = "c", .type = type_id::kString}});

  auto to_select = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "c", .type = type_id::kString}, Field{.name = "a", .type = type_id::kInt64}});

  auto plan = std::make_shared<plan::Scan>(plan::TableId{0}, to_select);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2), DatumStoreString("c")}, .is_null = Bitmask(3)}};

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{Tuple{.values = {DatumStoreString("c"), DatumStoreInt64(1)}, .is_null = Bitmask(2)}};

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionScan, ProjectionPreservesNulls) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64},
                                                                 Field{.name = "b", .type = type_id::kInt64},
                                                                 Field{.name = "c", .type = type_id::kString}});
  auto to_select = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "c", .type = type_id::kString}, Field{.name = "a", .type = type_id::kInt64}});
  Tuple tuple{.values = {DatumStoreInt64(2), DatumStoreString("value")}, .is_null = Bitmask(3)};
  tuple.is_null.Set(0, true);

  exec::IdToTable tables{{TableId{0}, MakeTableSource(schema, {tuple})}};
  auto stream = exec::CreateStream(std::make_shared<plan::Scan>(TableId{0}, to_select), tables);

  std::optional<Tuple> result = stream->Next();
  ASSERT_TRUE(result);
  ASSERT_EQ(result->values, std::vector<Datum>{DatumStoreString("value")});
  ASSERT_FALSE(result->is_null.Get(0));
  ASSERT_TRUE(result->is_null.Get(1));
  ASSERT_FALSE(stream->Next());
}

TEST(ExecutionScan, EmptyTable) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{{.name = "a", .type = type_id::kInt64}});
  exec::IdToTable tables{{TableId{0}, MakeTableSource(schema, {})}};

  auto stream = exec::CreateStream(std::make_shared<plan::Scan>(TableId{0}, schema), tables);

  ASSERT_FALSE(stream->Next());
}

TEST(ExecutionScan, SelectsRequestedTable) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{{.name = "a", .type = type_id::kInt64}});
  Tuple first{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)};
  Tuple second{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)};
  exec::IdToTable tables{{TableId{0}, MakeTableSource(schema, {first})},
                         {TableId{1}, MakeTableSource(schema, {second})}};

  auto stream = exec::CreateStream(std::make_shared<plan::Scan>(TableId{1}, schema), tables);

  ASSERT_EQ(Drain(stream), std::vector<Tuple>{second});
}

}  // namespace db
