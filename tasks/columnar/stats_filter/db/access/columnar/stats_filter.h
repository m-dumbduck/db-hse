#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace db::stats_filter {

using ColumnId = uint32_t;

struct IntRange {
  int64_t min;
  int64_t max;
};

class IStatsGetter {
 public:
  virtual std::optional<IntRange> GetStats(ColumnId column) const = 0;
  virtual ~IStatsGetter() = default;
};

enum class Match { kNone, kAll, kMaybe };
enum class CompareOp { kEqual, kNotEqual, kLess, kLessEqual, kGreater, kGreaterEqual };

class Predicate;
using PredicatePtr = std::shared_ptr<const Predicate>;

class Predicate {
 public:
  struct Comparison {
    ColumnId column;
    CompareOp op;
    int64_t value;
  };
  struct Conjunction {
    PredicatePtr left;
    PredicatePtr right;
  };
  struct Disjunction {
    PredicatePtr left;
    PredicatePtr right;
  };
  struct Negation {
    PredicatePtr operand;
  };
  using Node = std::variant<Comparison, Conjunction, Disjunction, Negation>;

  explicit Predicate(Node node) : node_(std::move(node)) {}
  const Node& GetNode() const { return node_; }

 private:
  Node node_;
};

inline PredicatePtr Compare(ColumnId column, CompareOp op, int64_t value) {
  return std::make_shared<Predicate>(Predicate::Comparison{column, op, value});
}

inline PredicatePtr And(PredicatePtr left, PredicatePtr right) {
  if (!left || !right) {
    throw std::invalid_argument("And requires two predicates");
  }
  return std::make_shared<Predicate>(Predicate::Conjunction{std::move(left), std::move(right)});
}

inline PredicatePtr Or(PredicatePtr left, PredicatePtr right) {
  if (!left || !right) {
    throw std::invalid_argument("Or requires two predicates");
  }
  return std::make_shared<Predicate>(Predicate::Disjunction{std::move(left), std::move(right)});
}

inline PredicatePtr Not(PredicatePtr operand) {
  if (!operand) {
    throw std::invalid_argument("Not requires a predicate");
  }
  return std::make_shared<Predicate>(Predicate::Negation{std::move(operand)});
}

Match Evaluate(const Predicate& predicate, const IStatsGetter& stats);

}  // namespace db::stats_filter
