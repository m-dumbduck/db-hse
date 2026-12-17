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

TEST(ExecutionExpression, Const) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  // SELECT 42
  auto expr = std::make_shared<expr::Const>(DatumStoreInt64(42));

  auto projection = std::make_shared<plan::Projection>(std::make_shared<plan::Scan>(plan::TableId{0}, schema),
                                                       std::vector<std::shared_ptr<expr::Expression>>{expr});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionExpression, Variable) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT b, a
  auto expr1 = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto expr2 = std::make_shared<expr::Variable>(0, type_id::kInt64);

  auto projection = std::make_shared<plan::Projection>(std::make_shared<plan::Scan>(plan::TableId{0}, schema),
                                                       std::vector<std::shared_ptr<expr::Expression>>{expr1, expr2});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(4)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(1)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(4), DatumStoreInt64(3)}, .is_null = Bitmask(2)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionExpression, ArithmeticAdd) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT a + b
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kAdd, var_a, var_b);

  auto projection = std::make_shared<plan::Projection>(std::make_shared<plan::Scan>(plan::TableId{0}, schema),
                                                       std::vector<std::shared_ptr<expr::Expression>>{expr});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(4)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(7)}, .is_null = Bitmask(1)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionExpression, ArithmeticMultiply) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT a * b
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kMult, var_a, var_b);

  auto projection = std::make_shared<plan::Projection>(std::make_shared<plan::Scan>(plan::TableId{0}, schema),
                                                       std::vector<std::shared_ptr<expr::Expression>>{expr});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(3)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(4), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(6)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(20)}, .is_null = Bitmask(1)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionExpression, ComparisonLess) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT a < b
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kLess, var_a, var_b);

  auto projection = std::make_shared<plan::Projection>(std::make_shared<plan::Scan>(plan::TableId{0}, schema),
                                                       std::vector<std::shared_ptr<expr::Expression>>{expr});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(2)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(0)}, .is_null = Bitmask(1)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionExpression, ComplexExpression) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64},
                                                                 Field{.name = "b", .type = type_id::kInt64},
                                                                 Field{.name = "c", .type = type_id::kInt64}});

  // SELECT (a + b) * c
  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto var_c = std::make_shared<expr::Variable>(2, type_id::kInt64);
  auto add_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kAdd, var_a, var_b);
  auto mult_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kMult, add_expr, var_c);

  auto projection = std::make_shared<plan::Projection>(std::make_shared<plan::Scan>(plan::TableId{0}, schema),
                                                       std::vector<std::shared_ptr<expr::Expression>>{mult_expr});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2), DatumStoreInt64(3)}, .is_null = Bitmask(3)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(3), DatumStoreInt64(4)}, .is_null = Bitmask(3)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(projection, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(9)}, .is_null = Bitmask(1)},   // (1 + 2) * 3 = 9
      Tuple{.values = {DatumStoreInt64(20)}, .is_null = Bitmask(1)},  // (2 + 3) * 4 = 20
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

}  // namespace db
