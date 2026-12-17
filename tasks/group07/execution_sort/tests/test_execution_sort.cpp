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

TEST(ExecutionSort, SingleKeyAscending) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT * FROM table ORDER BY a ASC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto sort = std::make_shared<plan::Sort>(scan, std::vector<uint32_t>{0}, std::vector<bool>{true});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, SingleKeyDescending) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT * FROM table ORDER BY a DESC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto sort = std::make_shared<plan::Sort>(scan, std::vector<uint32_t>{0}, std::vector<bool>{false});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, MultipleKeysAscending) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT * FROM table ORDER BY category ASC, value ASC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto sort = std::make_shared<plan::Sort>(scan, std::vector<uint32_t>{0, 1}, std::vector<bool>{true, true});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, MultipleKeysMixedDirection) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT * FROM table ORDER BY category ASC, value DESC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto sort = std::make_shared<plan::Sort>(scan, std::vector<uint32_t>{0, 1}, std::vector<bool>{true, false});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, EmptyTable) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto sort = std::make_shared<plan::Sort>(scan, std::vector<uint32_t>{0}, std::vector<bool>{true});

  std::vector<Tuple> table_tuples{};

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{};

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, SingleElement) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}});

  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto sort = std::make_shared<plan::Sort>(scan, std::vector<uint32_t>{0}, std::vector<bool>{true});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, WithFilter) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT * FROM table WHERE b > 10 ORDER BY a DESC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);

  auto var_b = std::make_shared<expr::Variable>(1, type_id::kInt64);
  auto const_10 = std::make_shared<expr::Const>(DatumStoreInt64(10));
  auto filter_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kGreater, var_b, const_10);

  auto filter = std::make_shared<plan::Filter>(scan, filter_expr);
  auto sort = std::make_shared<plan::Sort>(filter, std::vector<uint32_t>{0}, std::vector<bool>{false});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(15)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(4), DatumStoreInt64(8)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(5), DatumStoreInt64(25)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(5), DatumStoreInt64(25)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(15)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, AfterAggregation) {
  auto schema = std::make_shared<NamedSchema>(std::vector<Field>{Field{.name = "category", .type = type_id::kInt64},
                                                                 Field{.name = "value", .type = type_id::kInt64}});

  // SELECT category, SUM(value) FROM table GROUP BY category ORDER BY SUM(value) DESC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);
  auto aggregation =
      std::make_shared<plan::Aggregation>(scan, 1, std::vector<expr::AggregateFunction>{expr::AggregateFunction::kSum});
  auto sort = std::make_shared<plan::Sort>(aggregation, std::vector<uint32_t>{1}, std::vector<bool>{false});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(10)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(30)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(20)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(15)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(2), DatumStoreInt64(45)}, .is_null = Bitmask(2)},  // 30 + 15
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(30)}, .is_null = Bitmask(2)},  // 10 + 20
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(5)}, .is_null = Bitmask(2)},
  };

  ASSERT_EQ(all_values, expected);
}

TEST(ExecutionSort, WithProjection) {
  auto schema = std::make_shared<NamedSchema>(
      std::vector<Field>{Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kInt64}});

  // SELECT a * 2 as doubled FROM table ORDER BY doubled DESC
  auto scan = std::make_shared<plan::Scan>(plan::TableId{0}, schema);

  auto var_a = std::make_shared<expr::Variable>(0, type_id::kInt64);
  auto const_2 = std::make_shared<expr::Const>(DatumStoreInt64(2));
  auto mult_expr = std::make_shared<expr::Binary>(expr::BinaryFunction::kMult, var_a, const_2);

  auto projection = std::make_shared<plan::Projection>(scan, std::vector<std::shared_ptr<expr::Expression>>{mult_expr});
  auto sort = std::make_shared<plan::Sort>(projection, std::vector<uint32_t>{0}, std::vector<bool>{false});

  std::vector<Tuple> table_tuples{
      Tuple{.values = {DatumStoreInt64(3), DatumStoreInt64(100)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(1), DatumStoreInt64(200)}, .is_null = Bitmask(2)},
      Tuple{.values = {DatumStoreInt64(5), DatumStoreInt64(300)}, .is_null = Bitmask(2)},
  };

  exec::IdToTable tables{{plan::TableId{0}, MakeTableSource(schema, table_tuples)}};

  std::shared_ptr<IStream<Tuple>> stream = exec::CreateStream(sort, tables);

  std::vector<Tuple> all_values = Drain(stream);
  std::vector<Tuple> expected{
      Tuple{.values = {DatumStoreInt64(10)}, .is_null = Bitmask(1)},  // 5 * 2
      Tuple{.values = {DatumStoreInt64(6)}, .is_null = Bitmask(1)},   // 3 * 2
      Tuple{.values = {DatumStoreInt64(2)}, .is_null = Bitmask(1)},   // 1 * 2
  };

  ASSERT_EQ(all_values, expected);
}

}  // namespace db
