#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "db/concurrency/view_equivalence.h"

namespace db::concurrency {
namespace {

Operation Read(uint64_t transaction_id, std::string item) {
  return {Operation::Type::kRead, transaction_id, std::move(item)};
}

Operation Write(uint64_t transaction_id, std::string item) {
  return {Operation::Type::kWrite, transaction_id, std::move(item)};
}

TEST(ViewEquivalence, EmptyAndDifferentOperationSets) {
  EXPECT_TRUE(AreViewEquivalent({}, {}));
  EXPECT_FALSE(AreViewEquivalent({}, {Read(1, "x")}));
  EXPECT_FALSE(AreViewEquivalent({Read(1, "x")}, {Read(2, "x")}));
  EXPECT_FALSE(AreViewEquivalent({Read(1, "x")}, {Read(1, "y")}));
  EXPECT_FALSE(AreViewEquivalent({Read(1, "x")}, {Write(1, "x")}));
}

TEST(ViewEquivalence, IndependentTransactions) {
  const Schedule lhs{Read(1, "x"), Write(1, "x"), Read(2, "y"), Write(2, "y")};
  const Schedule rhs{Read(2, "y"), Read(1, "x"), Write(2, "y"), Write(1, "x")};
  EXPECT_TRUE(AreViewEquivalent(lhs, rhs));
  EXPECT_TRUE(AreViewEquivalent(rhs, lhs));
  EXPECT_TRUE(AreViewEquivalent(lhs, lhs));
}

TEST(ViewEquivalence, ReadOnlyTransactions) {
  EXPECT_TRUE(
      AreViewEquivalent({Read(1, "x"), Read(1, "y"), Read(2, "x")}, {Read(2, "x"), Read(1, "y"), Read(1, "x")}));
}

TEST(ViewEquivalence, InitialReadVersusWrittenValue) {
  EXPECT_FALSE(AreViewEquivalent({Read(1, "x"), Write(2, "x")}, {Write(2, "x"), Read(1, "x")}));
}

TEST(ViewEquivalence, DifferentWritersWithIdenticalInputs) {
  EXPECT_FALSE(
      AreViewEquivalent({Write(1, "x"), Read(3, "x"), Write(2, "x")}, {Write(1, "x"), Write(2, "x"), Read(3, "x")}));
}

TEST(ViewEquivalence, FinalWritesMustMatch) {
  EXPECT_FALSE(AreViewEquivalent({Write(1, "x"), Write(2, "x")}, {Write(2, "x"), Write(1, "x")}));
  // These schedules are view equivalent despite a different order of conflicting writes.
  EXPECT_TRUE(
      AreViewEquivalent({Write(1, "x"), Write(2, "x"), Write(3, "x")}, {Write(2, "x"), Write(1, "x"), Write(3, "x")}));
}

TEST(ViewEquivalence, OverwrittenWritesDoNotHideDifferentReads) {
  const Schedule lhs{Read(1, "x"), Write(2, "x"), Write(1, "y"), Write(3, "y")};
  const Schedule rhs{Write(2, "x"), Read(1, "x"), Write(1, "y"), Write(3, "y")};
  EXPECT_FALSE(AreViewEquivalent(lhs, rhs));
}

TEST(ViewEquivalence, ReadArgumentsHaveCanonicalOrder) {
  const Schedule lhs{Read(1, "x"), Read(1, "y"), Write(1, "z"), Write(1, "w"), Read(2, "z")};
  const Schedule rhs{Read(1, "y"), Read(1, "x"), Write(1, "w"), Write(1, "z"), Read(2, "z")};
  EXPECT_TRUE(AreViewEquivalent(lhs, rhs));
}

TEST(ViewEquivalence, DependenciesAcrossItemsAndTransactions) {
  const Schedule lhs{Read(1, "x"), Write(1, "y"), Read(2, "y"), Write(2, "z"), Read(3, "z")};
  const Schedule rhs{Read(1, "x"), Read(2, "y"), Write(1, "y"), Write(2, "z"), Read(3, "z")};
  EXPECT_FALSE(AreViewEquivalent(lhs, rhs));
}

TEST(ViewEquivalence, ReadsOfOtherItemsAfterWrite) {
  const Schedule lhs{Read(1, "x"), Write(1, "x"), Read(1, "y"), Write(1, "z"), Write(2, "w")};
  const Schedule rhs{Write(2, "w"), Read(1, "x"), Write(1, "x"), Read(1, "y"), Write(1, "z")};
  EXPECT_TRUE(AreViewEquivalent(lhs, rhs));
}

TEST(ViewEquivalence, ReadAfterBlindWriteChangesLaterWriteArguments) {
  const Schedule lhs{Write(1, "x"), Read(1, "y"), Write(1, "z")};
  const Schedule rhs{Write(1, "x"), Write(1, "z"), Read(1, "y")};
  EXPECT_FALSE(AreViewEquivalent(lhs, rhs));
  EXPECT_FALSE(AreViewEquivalent(rhs, lhs));
}

TEST(ViewEquivalence, EveryWriteUsesReadsSoFar) {
  const Schedule lhs{Read(1, "a"), Write(1, "x"), Read(1, "b"), Write(1, "y"), Read(1, "c"), Write(1, "z")};
  const Schedule rhs{Read(1, "a"), Write(1, "x"), Read(1, "b"), Write(1, "y"), Write(1, "z"), Read(1, "c")};
  EXPECT_FALSE(AreViewEquivalent(lhs, rhs));
}

TEST(ViewEquivalence, FutureReadsDoNotAffectEarlierWrites) {
  EXPECT_FALSE(AreViewEquivalent({Write(1, "x"), Read(1, "y")}, {Read(1, "y"), Write(1, "x")}));
}

}  // namespace
}  // namespace db::concurrency
