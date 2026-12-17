#pragma once

#include <memory>

#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db::expr {

enum class ExpressionType {
  kConst,
  kVariable,
  kBinary,
};

struct Expression {
  explicit Expression(ExpressionType et) : expr_type(et) {}

  const ExpressionType expr_type;

 protected:
  ~Expression() = default;
};

struct Const : public Expression {
  explicit Const(Datum d) : Expression(ExpressionType::kConst), value(std::move(d)) {}

  Datum value;
};

struct Variable : public Expression {
  explicit Variable(uint32_t p, TypeId t) : Expression(ExpressionType::kVariable), position(p), type_id(t) {}

  uint32_t position;
  TypeId type_id;
};

enum class BinaryFunction {
  kAdd,
  kSub,
  kMult,
  kDiv,
  kAnd,
  kOr,
  kLess,
  kGreater,
  kEqual,
  kNotEqual,
  kLessOrEqual,
  kGreaterOrEqual,
};

struct Binary : public Expression {
  explicit Binary(BinaryFunction f, std::shared_ptr<Expression> l, std::shared_ptr<Expression> r)
      : Expression(ExpressionType::kBinary), function(f), lhs(std::move(l)), rhs(std::move(r)) {}

  BinaryFunction function;
  std::shared_ptr<Expression> lhs;
  std::shared_ptr<Expression> rhs;
};

enum class AggregateFunction {
  kCount,
  kSum,
  kAvg,
  kMin,
  kMax,
};

}  // namespace db::expr
