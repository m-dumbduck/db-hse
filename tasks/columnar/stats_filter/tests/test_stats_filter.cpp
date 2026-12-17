#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <limits>
#include <random>
#include <unordered_map>
#include <vector>

#include "db/access/columnar/stats_filter.h"

namespace db::stats_filter {
namespace {

class MapStats final : public IStatsGetter {
 public:
  std::optional<IntRange> GetStats(ColumnId column) const override {
    const auto it = columns.find(column);
    return it == columns.end() ? std::nullopt : std::optional(it->second);
  }

  std::unordered_map<ColumnId, IntRange> columns;
};

constexpr std::array kComparisons{CompareOp::kEqual,     CompareOp::kNotEqual, CompareOp::kLess,
                                  CompareOp::kLessEqual, CompareOp::kGreater,  CompareOp::kGreaterEqual};

bool CompareValue(int64_t left, CompareOp op, int64_t right) {
  switch (op) {
    case CompareOp::kEqual:
      return left == right;
    case CompareOp::kNotEqual:
      return left != right;
    case CompareOp::kLess:
      return left < right;
    case CompareOp::kLessEqual:
      return left <= right;
    case CompareOp::kGreater:
      return left > right;
    case CompareOp::kGreaterEqual:
      return left >= right;
  }
  throw std::logic_error("Invalid comparison operation");
}

TEST(StatsFilter, ComparisonsIncludingIntegerLimits) {
  const std::array<int64_t, 7> values{std::numeric_limits<int64_t>::min(), -2, -1, 0, 1, 2,
                                      std::numeric_limits<int64_t>::max()};
  MapStats stats;
  for (size_t first = 0; first < values.size(); ++first) {
    for (size_t last = first; last < values.size(); ++last) {
      stats.columns[0] = {values[first], values[last]};
      for (int64_t constant : values) {
        for (CompareOp op : kComparisons) {
          SCOPED_TRACE(::testing::Message() << "range=[" << values[first] << "," << values[last]
                                            << "], op=" << static_cast<int>(op) << ", constant=" << constant);
          bool any = false;
          bool all = true;
          for (size_t i = first; i <= last; ++i) {
            const bool matches = CompareValue(values[i], op, constant);
            any |= matches;
            all &= matches;
          }
          const Match expected = all ? Match::kAll : (any ? Match::kMaybe : Match::kNone);
          EXPECT_EQ(Evaluate(*Compare(0, op, constant), stats), expected);
        }
      }
    }
  }
}

TEST(StatsFilter, LogicalTables) {
  MapStats stats;
  stats.columns[0] = {0, 1};
  const std::array predicates{Compare(0, CompareOp::kEqual, -1), Compare(0, CompareOp::kGreaterEqual, 0),
                              Compare(0, CompareOp::kEqual, 0)};
  constexpr Match kAnd[3][3] = {{Match::kNone, Match::kNone, Match::kNone},
                                {Match::kNone, Match::kAll, Match::kMaybe},
                                {Match::kNone, Match::kMaybe, Match::kMaybe}};
  constexpr Match kOr[3][3] = {{Match::kNone, Match::kAll, Match::kMaybe},
                               {Match::kAll, Match::kAll, Match::kAll},
                               {Match::kMaybe, Match::kAll, Match::kMaybe}};
  constexpr std::array kNot{Match::kAll, Match::kNone, Match::kMaybe};
  for (size_t left = 0; left < predicates.size(); ++left) {
    EXPECT_EQ(Evaluate(*Not(predicates[left]), stats), kNot[left]);
    for (size_t right = 0; right < predicates.size(); ++right) {
      EXPECT_EQ(Evaluate(*And(predicates[left], predicates[right]), stats), kAnd[left][right]);
      EXPECT_EQ(Evaluate(*Or(predicates[left], predicates[right]), stats), kOr[left][right]);
    }
  }
}

TEST(StatsFilter, MissingStatisticsAreLocalUncertainty) {
  MapStats stats;
  stats.columns[0] = {10, 20};
  for (CompareOp op : kComparisons) {
    const auto unknown = Compare(42, op, 15);
    EXPECT_EQ(Evaluate(*unknown, stats), Match::kMaybe);
    EXPECT_EQ(Evaluate(*Not(unknown), stats), Match::kMaybe);
    const auto impossible = Compare(0, CompareOp::kGreater, 100);
    const auto certain = Compare(0, CompareOp::kGreater, 0);
    for (bool reverse : {false, true}) {
      EXPECT_EQ(Evaluate(*And(reverse ? unknown : impossible, reverse ? impossible : unknown), stats), Match::kNone);
      EXPECT_EQ(Evaluate(*Or(reverse ? unknown : impossible, reverse ? impossible : unknown), stats), Match::kMaybe);
      EXPECT_EQ(Evaluate(*And(reverse ? unknown : certain, reverse ? certain : unknown), stats), Match::kMaybe);
      EXPECT_EQ(Evaluate(*Or(reverse ? unknown : certain, reverse ? certain : unknown), stats), Match::kAll);
    }
  }
}

TEST(StatsFilter, NestedPredicatesUseColumnIds) {
  MapStats stats;
  stats.columns = {{4, {10, 19}}, {8, {100, 100}}};
  const auto range = And(Compare(4, CompareOp::kGreaterEqual, 10), Compare(4, CompareOp::kLess, 20));
  const auto predicate = Not(Or(Not(range), Compare(8, CompareOp::kNotEqual, 100)));
  EXPECT_EQ(Evaluate(*predicate, stats), Match::kAll);
  stats.columns[8] = {99, 100};
  EXPECT_EQ(Evaluate(*predicate, stats), Match::kMaybe);
  stats.columns[4] = {20, 30};
  EXPECT_EQ(Evaluate(*predicate, stats), Match::kNone);
}

TEST(StatsFilter, MaybeDoesNotPromiseMatchingRows) {
  MapStats stats;
  stats.columns[0] = {10, 100};
  EXPECT_EQ(Evaluate(*Compare(0, CompareOp::kEqual, 50), stats), Match::kMaybe);
}

using Row = std::array<int64_t, 3>;

bool EvaluateRow(const Predicate& predicate, const Row& row) {
  const auto& node = predicate.GetNode();
  if (const auto* cmp = std::get_if<Predicate::Comparison>(&node)) {
    return CompareValue(row.at(cmp->column), cmp->op, cmp->value);
  }
  if (const auto* conjunction = std::get_if<Predicate::Conjunction>(&node)) {
    return EvaluateRow(*conjunction->left, row) && EvaluateRow(*conjunction->right, row);
  }
  if (const auto* disjunction = std::get_if<Predicate::Disjunction>(&node)) {
    return EvaluateRow(*disjunction->left, row) || EvaluateRow(*disjunction->right, row);
  }
  return !EvaluateRow(*std::get<Predicate::Negation>(node).operand, row);
}

PredicatePtr RandomPredicate(std::mt19937& random, int depth) {
  const auto kind = random() % 4;
  if (depth == 0 || kind == 0) {
    const auto column = static_cast<ColumnId>(random() % 3);
    const auto op = kComparisons[random() % kComparisons.size()];
    const auto value = static_cast<int64_t>(random() % 11) - 5;
    return Compare(column, op, value);
  }
  auto left = RandomPredicate(random, depth - 1);
  if (kind == 1) {
    return Not(left);
  }
  auto right = RandomPredicate(random, depth - 1);
  return kind == 2 ? And(left, right) : Or(left, right);
}

TEST(StatsFilter, ProofsAgreeWithActualRows) {
  std::mt19937 random(2101);
  for (int trial = 0; trial < 500; ++trial) {
    SCOPED_TRACE(trial);
    std::vector<Row> rows(1 + random() % 8);
    for (auto& row : rows) {
      for (auto& value : row) {
        value = static_cast<int64_t>(random() % 9) - 4;
      }
    }
    MapStats stats;
    for (ColumnId column = 0; column < 3; ++column) {
      if (random() % 4 == 0) {
        continue;
      }
      IntRange range{rows.front()[column], rows.front()[column]};
      for (const auto& row : rows) {
        range.min = std::min(range.min, row[column]);
        range.max = std::max(range.max, row[column]);
      }
      stats.columns[column] = range;
    }
    const auto predicate = RandomPredicate(random, 4);
    const Match result = Evaluate(*predicate, stats);
    const auto matches =
        std::count_if(rows.begin(), rows.end(), [&](const auto& row) { return EvaluateRow(*predicate, row); });
    if (result == Match::kNone) {
      EXPECT_EQ(matches, 0);
    } else if (result == Match::kAll) {
      EXPECT_EQ(static_cast<size_t>(matches), rows.size());
    }
  }
}

}  // namespace
}  // namespace db::stats_filter
