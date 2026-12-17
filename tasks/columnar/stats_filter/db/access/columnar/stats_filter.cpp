#include "db/access/columnar/stats_filter.h"

#include "db/common/macro.h"

namespace db::stats_filter {

namespace {


Match CompareRange(const IntRange& r, CompareOp op, int64_t c) {
  switch (op) {
    case CompareOp::kEqual:
      if (c < r.min || c > r.max) {
        return Match::kNone;
      }
      if (r.min == c && r.max == c) {
        return Match::kAll;
      }
      return Match::kMaybe;
    case CompareOp::kNotEqual:
      if (c < r.min || c > r.max) {
        return Match::kAll;
      }
      if (r.min == c && r.max == c) {
        return Match::kNone;
      }
      return Match::kMaybe;
    case CompareOp::kLess:
      if (r.max < c) {
        return Match::kAll;
      }
      if (r.min >= c) {
        return Match::kNone;
      }
      return Match::kMaybe;
    case CompareOp::kLessEqual:
      if (r.max <= c) {
        return Match::kAll;
      }
      if (r.min > c) {
        return Match::kNone;
      }
      return Match::kMaybe;
    case CompareOp::kGreater:
      if (r.min > c) {
        return Match::kAll;
      }
      if (r.max <= c) {
        return Match::kNone;
      }
      return Match::kMaybe;
    case CompareOp::kGreaterEqual:
      if (r.min >= c) {
        return Match::kAll;
      }
      if (r.max < c) {
        return Match::kNone;
      }
      return Match::kMaybe;
  }
  return Match::kMaybe;
}


}

Match Evaluate(const Predicate& predicate, const IStatsGetter& stats) {
  auto node = predicate.GetNode();
  auto comp = std::get_if<Predicate::Comparison>(&node);
  if (comp) {
    std::optional<IntRange> range = stats.GetStats(comp->column);
    if (!range) {
      return Match::kMaybe;
    }
    return CompareRange(range.value(), comp->op, comp->value);
  }
  auto conj = std::get_if<Predicate::Conjunction>(&node);
  if (conj) {
    Match left = Evaluate(*conj->left, stats);
    Match right = Evaluate(*conj->right, stats);
    if (left == Match::kNone || right == Match::kNone) {
      return Match::kNone;
    }
    if (left == Match::kAll && right == Match::kAll) {
      return Match::kAll;
    }
    return Match::kMaybe;
  }

  auto disj = std::get_if<Predicate::Disjunction>(&node);
  if (disj) {
    Match left = Evaluate(*disj->left, stats);
    Match right = Evaluate(*disj->right, stats);
    if (left == Match::kAll || right == Match::kAll) {
      return Match::kAll;
    }
    if (left == Match::kNone && right == Match::kNone) {
      return Match::kNone;
    }
    return Match::kMaybe;
  }

  auto neg = std::get_if<Predicate::Negation>(&node);
  Match next = Evaluate(*neg->operand, stats);
  if (next == Match::kAll) {
    return Match::kNone;
  }
  if (next == Match::kNone) {
    return Match::kAll;
  }
  return Match::kMaybe;
  
}

}  // namespace db::stats_filter
