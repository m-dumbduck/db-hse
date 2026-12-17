#include "db/execution/aggregation.h"
#include "db/types/datum.h"
#include "gtest/gtest.h"

namespace db {

TEST(AggregationState, Count) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kCount);

  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(20));
  state->Update(DatumStoreInt64(30));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 3);
}

TEST(AggregationState, CountEmpty) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kCount);

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 0);
}

TEST(AggregationState, Sum) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kSum);

  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(20));
  state->Update(DatumStoreInt64(30));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 60);
}

TEST(AggregationState, SumEmpty) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kSum);

  ASSERT_FALSE(state->GetResult());
}

TEST(AggregationState, SumNegative) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kSum);

  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(-5));
  state->Update(DatumStoreInt64(3));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 8);
}

TEST(AggregationState, Avg) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kAvg);

  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(20));
  state->Update(DatumStoreInt64(30));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 20);
}

TEST(AggregationState, AvgRounding) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kAvg);

  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(11));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 10);  // Integer division: 21 / 2 = 10
}

TEST(AggregationState, AvgEmpty) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kAvg);

  ASSERT_FALSE(state->GetResult());
}

TEST(AggregationState, Min) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMin);

  state->Update(DatumStoreInt64(30));
  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(20));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 10);
}

TEST(AggregationState, MinSingle) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMin);

  state->Update(DatumStoreInt64(42));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 42);
}

TEST(AggregationState, MinNegative) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMin);

  state->Update(DatumStoreInt64(5));
  state->Update(DatumStoreInt64(-10));
  state->Update(DatumStoreInt64(3));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), -10);
}

TEST(AggregationState, Max) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMax);

  state->Update(DatumStoreInt64(10));
  state->Update(DatumStoreInt64(30));
  state->Update(DatumStoreInt64(20));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 30);
}

TEST(AggregationState, MaxSingle) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMax);

  state->Update(DatumStoreInt64(42));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), 42);
}

TEST(AggregationState, MaxNegative) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMax);

  state->Update(DatumStoreInt64(-5));
  state->Update(DatumStoreInt64(-10));
  state->Update(DatumStoreInt64(-3));

  std::optional<Datum> result = state->GetResult();
  ASSERT_TRUE(result);
  ASSERT_EQ(DatumLoadInt64(*result), -3);
}

TEST(AggregationState, MinEmpty) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMin);
  ASSERT_FALSE(state->GetResult());
}

TEST(AggregationState, MaxEmpty) {
  auto state = exec::CreateAggregateState(expr::AggregateFunction::kMax);
  ASSERT_FALSE(state->GetResult());
}

}  // namespace db
