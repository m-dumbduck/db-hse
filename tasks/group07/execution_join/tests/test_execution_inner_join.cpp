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

TEST(ExecutionInnerJoin, Simple) {
  auto schema_lhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64},
                                                                     Field{.name = "value", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}, Field{.name = "name", .type = type_id::kInt64}});

  // SELECT * FROM lhs INNER JOIN rhs ON lhs.id = rhs.id
  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);  // lhs.id
  auto rhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);  // rhs.id

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  std::vector<Tuple> lhs_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
  };

  std::vector<Tuple> rhs_tuples{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(200)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(300)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(4), DatumStoreInt64(400)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(inner_join, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20), DatumStoreInt64(2), DatumStoreInt64(200)},
            .is_null = Bitmask(4)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(30), DatumStoreInt64(3), DatumStoreInt64(300)},
            .is_null = Bitmask(4)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionInnerJoin, NoMatches) {
  auto schema_lhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}});

  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto rhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  std::vector<Tuple> lhs_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
  };

  std::vector<Tuple> rhs_tuples{
      Tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(4)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(inner_join, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{};

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionInnerJoin, MultipleMatches) {
  auto schema_lhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                     Field{.name = "value", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                     Field{.name = "name", .type = type_id::kInt64}});

  // Test case where one left row matches multiple right rows
  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);  // category
  auto rhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);  // category

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  std::vector<Tuple> lhs_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
  };

  std::vector<Tuple> rhs_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(100)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(101)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(200)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(inner_join, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10), DatumStoreInt64(1), DatumStoreInt64(100)},
            .is_null = Bitmask(4)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10), DatumStoreInt64(1), DatumStoreInt64(101)},
            .is_null = Bitmask(4)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20), DatumStoreInt64(2), DatumStoreInt64(200)},
            .is_null = Bitmask(4)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionInnerJoin, EmptyLeft) {
  auto schema_lhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}});

  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto rhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  std::vector<Tuple> lhs_tuples{};

  std::vector<Tuple> rhs_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(inner_join, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{};

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionInnerJoin, EmptyRight) {
  auto schema_lhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64}});

  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto rhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  std::vector<Tuple> lhs_tuples{
      Tuple{.values = {DatumStoreInt64(1)}, .is_null = Bitmask(1)},
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},
  };

  std::vector<Tuple> rhs_tuples{};

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(inner_join, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{};

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionInnerJoin, WithExpression) {
  auto schema_lhs = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "c", .type = type_id::kInt64}, Field{.name = "d", .type = type_id::kInt64}});

  // SELECT * FROM lhs INNER JOIN rhs ON lhs.a + lhs.b = rhs.c + rhs.d
  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto lhs_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto lhs_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kAdd, lhs_a, lhs_b);

  auto rhs_c = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto rhs_d = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto rhs_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kAdd, rhs_c, rhs_d);

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  std::vector<Tuple> lhs_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(2)}, .is_null = Bitmask(2)},  // sum = 3
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(4)}, .is_null = Bitmask(2)},  // sum = 7
      Tuple{.values = {DatumStoreInt64(5), DatumStoreInt64(5)}, .is_null = Bitmask(2)},  // sum = 10
  };

  std::vector<Tuple> rhs_tuples{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(5)}, .is_null = Bitmask(2)},  // sum = 7
      Tuple{.values = {DatumStoreInt64(6), DatumStoreInt64(4)}, .is_null = Bitmask(2)},  // sum = 10
      Tuple{.values = {DatumStoreInt64(8), DatumStoreInt64(8)}, .is_null = Bitmask(2)},  // sum = 16
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(inner_join, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(4), DatumStoreInt64(2), DatumStoreInt64(5)},
            .is_null = Bitmask(4)},  // 3+4 = 2+5 = 7
      Tuple{.values = {DatumStoreInt64(5), DatumStoreInt64(5), DatumStoreInt64(6), DatumStoreInt64(4)},
            .is_null = Bitmask(4)},  // 5+5 = 6+4 = 10
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionInnerJoin, WithFilter) {
  auto schema_lhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64},
                                                                     Field{.name = "value", .type = type_id::kInt64}});
  auto schema_rhs = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "id", .type = type_id::kInt64},
                                                                     Field{.name = "price", .type = type_id::kInt64}});

  // SELECT * FROM lhs INNER JOIN rhs ON lhs.id = rhs.id WHERE lhs.value + rhs.price > 100
  auto scan_lhs = std::make_shared<plan::Scan>(plan::TableId{0}, schema_lhs);
  auto scan_rhs = std::make_shared<plan::Scan>(plan::TableId{1}, schema_rhs);

  auto lhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);  // lhs.id
  auto rhs_expr = std::make_shared<expr::Variable>(0, type_id::kInt64);  // rhs.id

  auto inner_join = std::make_shared<plan::InnerJoin>(scan_lhs, scan_rhs, lhs_expr, rhs_expr);

  // Filter: lhs.value + rhs.price > 100
  auto var_value = std::make_shared<expr::Variable>(1, type_id::kInt64);  // lhs.value at position 1
  auto var_price = std::make_shared<expr::Variable>(3, type_id::kInt64);  // rhs.price at position 3
  auto sum_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kAdd, var_value, var_price);
  auto const_100 = std::make_shared<expr::Const>(DatumStoreInt64(100));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, sum_expr, const_100);

  auto filter = std::make_shared<plan::Filter>(inner_join, filter_expr);

  std::vector<Tuple> lhs_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(50)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(60)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(70)}, .is_null = Bitmask(2)},
  };

  std::vector<Tuple> rhs_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(40)}, .is_null = Bitmask(2)},  // 50 + 40 = 90 <= 100
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(50)}, .is_null = Bitmask(2)},  // 60 + 50 = 110 > 100
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(35)}, .is_null = Bitmask(2)},  // 70 + 35 = 105 > 100
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema_lhs, lhs_tuples)},
                         {plan::TableId{1}, MakeTableSource(schema_rhs, rhs_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(filter, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(60), DatumStoreInt64(2), DatumStoreInt64(50)},
            .is_null = Bitmask(4)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(70), DatumStoreInt64(3), DatumStoreInt64(35)},
            .is_null = Bitmask(4)},
  };

  std::sort(all_values.begin(), all_values.end(), NaiveTupleComparator{});
  std::sort(expected.begin(), expected.end(), NaiveTupleComparator{});

  ASSERT_EQ(all_values, expected);
}

}  // namespace db
