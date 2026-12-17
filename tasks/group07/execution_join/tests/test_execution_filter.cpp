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

TEST(ExecutionFilter, SimpleComparison) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT * FROM table WHERE a > 5
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto const_5 = std::make_shared<expr::Const>(DatumStoreInt64(5));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, var_a, const_5);

  auto plan = std::make_shared<plan::Filter>(std::make_shared<plan::Scan>(plan::TableId{0}, schema), filter_expr);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(7), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(9), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(7), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(9), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionFilter, EqualityFilter) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT * FROM table WHERE a == 3
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto const_3 = std::make_shared<expr::Const>(DatumStoreInt64(3));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kEqual, var_a, const_3);

  auto plan = std::make_shared<plan::Filter>(std::make_shared<plan::Scan>(plan::TableId{0}, schema), filter_expr);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionFilter, ComplexExpression) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT * FROM table WHERE (a + b) > 10
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto add_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kAdd, var_a, var_b);
  auto const_10 = std::make_shared<expr::Const>(DatumStoreInt64(10));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, add_expr, const_10);

  auto plan = std::make_shared<plan::Filter>(std::make_shared<plan::Scan>(plan::TableId{0}, schema), filter_expr);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(6), DatumStoreInt64(7)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(3)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(9), DatumStoreInt64(4)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(6), DatumStoreInt64(7)}, .is_null = Bitmask(2)},  // 6 + 7 = 13 > 10
      Tuple{.values = {DatumStoreInt64(9), DatumStoreInt64(4)}, .is_null = Bitmask(2)},  // 9 + 4 = 13 > 10
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionFilter, FilterAll) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT * FROM table WHERE a > 100
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto const_100 = std::make_shared<expr::Const>(DatumStoreInt64(100));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, var_a, const_100);

  auto plan = std::make_shared<plan::Filter>(std::make_shared<plan::Scan>(plan::TableId{0}, schema), filter_expr);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{};

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionFilter, FilterNone) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT * FROM table WHERE a >= 0
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto const_0 = std::make_shared<expr::Const>(DatumStoreInt64(0));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreaterOrEqual, var_a, const_0);

  auto plan = std::make_shared<plan::Filter>(std::make_shared<plan::Scan>(plan::TableId{0}, schema), filter_expr);

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(plan, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected = table_tuples;

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionFilter, WithProjection) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT a * 2 FROM table WHERE b > 20
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto const_2 = std::make_shared<expr::Const>(DatumStoreInt64(2));
  auto const_20 = std::make_shared<expr::Const>(DatumStoreInt64(20));

  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, var_b, const_20);
  auto proj_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kMult, var_a, const_2);

  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto filter = std::make_shared<plan::Filter>(scan, filter_expr);
  auto projection =
      std::make_shared<plan::Projection>(filter, std::vector<std::shared_ptr<expr::Expression>>{proj_expr});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(5), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(7), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(15)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(9), DatumStoreInt64(40)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(14)}, .is_null = Bitmask(1)},  // 7 * 2, b=30>20
      Tuple{.values = {DatumStoreInt64(18)}, .is_null = Bitmask(1)},  // 9 * 2, b=40>20
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

}  // namespace db
