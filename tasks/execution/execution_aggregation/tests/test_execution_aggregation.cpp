#include <algorithm>

#include "db/common/stream.h"
#include "db/execution/node.h"
#include "db/plan/expression.h"
#include "db/plan/node.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"
#include "tests/utils/execution.h"

namespace db {

TEST(ExecutionAggregation, GlobalCount) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT COUNT(a) FROM table
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation = std::make_shared<plan::Aggregation>(
      scan, 0, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kCount});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GlobalSum) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT SUM(a) FROM table
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation =
      std::make_shared<plan::Aggregation>(scan, 0, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kSum});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(10)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(20)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(30)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(60)}, .is_null = Bitmask(1)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GlobalAvg) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT AVG(a) FROM table
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation =
      std::make_shared<plan::Aggregation>(scan, 0, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kAvg});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(10)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(20)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(30)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(20)}, .is_null = Bitmask(1)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GlobalMinMax) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT MIN(a), MAX(a) FROM table
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto projection = std::make_shared<plan::Projection>(scan, std::vector<std::shared_ptr<expr::Expression>>{
                                                                 std::make_shared<expr::Variable>(0, type_id::kInt64),
                                                                 std::make_shared<expr::Variable>(0, type_id::kInt64),
                                                             });
  auto aggregation = std::make_shared<plan::Aggregation>(
      projection, 0,
      std::vector<expr::AggregateFunction>{expr::AggregateFunction::kMin, expr::AggregateFunction::kMax});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(30)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(10)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(20)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(10), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GroupByCount) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT category, COUNT(value) FROM table GROUP BY category
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation = std::make_shared<plan::Aggregation>(
      scan, 1, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kCount});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(50)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(3)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(2)}, .is_null = Bitmask(2)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GroupBySum) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT category, SUM(value) FROM table GROUP BY category
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation =
      std::make_shared<plan::Aggregation>(scan, 1, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kSum});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(60)}, .is_null = Bitmask(2)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GroupByMultipleAggregates) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT category, COUNT(value), SUM(value), AVG(value) FROM table GROUP BY category
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto projection = std::make_shared<plan::Projection>(
      scan, std::vector<std::shared_ptr<expr::Expression>>{
                std::make_shared<expr::Variable>(0, type_id::kInt64),  // category
                std::make_shared<expr::Variable>(1, type_id::kInt64),  // value for COUNT
                std::make_shared<expr::Variable>(1, type_id::kInt64),  // value for SUM
                std::make_shared<expr::Variable>(1, type_id::kInt64),  // value for AVG
            });
  auto aggregation = std::make_shared<plan::Aggregation>(
      projection, 1,
      std::vector<expr::AggregateFunction>{expr::AggregateFunction::kCount, expr::AggregateFunction::kSum,
                                           expr::AggregateFunction::kAvg});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(3), DatumStoreInt64(60), DatumStoreInt64(20)},
            .is_null = Bitmask(4)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, GroupByMultipleKeys) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "cat1", .type = type_id::kInt64},
                                                                 Field{.name = "cat2", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT cat1, cat2, SUM(value) FROM table GROUP BY cat1, cat2
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation =
      std::make_shared<plan::Aggregation>(scan, 2, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kSum});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(3)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(3)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(3)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(1), DatumStoreInt64(40)}, .is_null = Bitmask(3)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(1), DatumStoreInt64(40)}, .is_null = Bitmask(3)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(3)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(1), DatumStoreInt64(40)}, .is_null = Bitmask(3)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionAggregation, WithFilter) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT category, SUM(value) FROM table WHERE value > 15 GROUP BY category
  auto var_value = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto const_15 = std::make_shared<expr::Const>(DatumStoreInt64(15));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, var_value, const_15);

  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto filter = std::make_shared<plan::Filter>(scan, filter_expr);
  auto aggregation = std::make_shared<plan::Aggregation>(
      filter, 1, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kSum});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(aggregation, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

}  // namespace db
