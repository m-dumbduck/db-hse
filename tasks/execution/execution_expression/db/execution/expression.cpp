#include "db/execution/expression.h"

#include <limits>
#include <stdexcept>
#include <variant>

#include "db/common/macro.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"

namespace db::expr {

Value Evaluate(const std::shared_ptr<Expression>& expr, const Tuple& tuple) {
  switch (expr->expr_type) {
    case ExpressionType::kConst: {
      auto const_expr = std::static_pointer_cast<Const>(expr);
      return const_expr->value;
    }
    case ExpressionType::kVariable: {
      auto var_expr = std::static_pointer_cast<Variable>(expr);
      if (IsNull(tuple, var_expr->position)) {
        return std::nullopt;
      }
      return GetDatum(tuple, var_expr->position);
    }
    case ExpressionType::kBinary: {
      auto binary = std::static_pointer_cast<Binary>(expr);
      Value lhs = Evaluate(binary->lhs, tuple);
      Value rhs = Evaluate(binary->rhs, tuple);

      switch (binary->function) {
        case BinaryFunction::kAdd:
          return DatumStoreInt64(DatumLoadInt64(*lhs) + DatumLoadInt64(*rhs));

        case BinaryFunction::kSub:
          return DatumStoreInt64(DatumLoadInt64(*lhs) - DatumLoadInt64(*rhs));

        case BinaryFunction::kMult:
          return DatumStoreInt64(DatumLoadInt64(*lhs) * DatumLoadInt64(*rhs));

        case BinaryFunction::kDiv:
          return DatumStoreInt64(DatumLoadInt64(*lhs) / DatumLoadInt64(*rhs));

        case BinaryFunction::kAnd:
          return DatumStoreInt64(DatumLoadInt64(*lhs) != 0 && DatumLoadInt64(*rhs) != 0);

        case BinaryFunction::kOr:
          return DatumStoreInt64(DatumLoadInt64(*lhs) != 0 || DatumLoadInt64(*rhs) != 0);

        case BinaryFunction::kLess:
          return DatumStoreInt64(*lhs < *rhs);

        case BinaryFunction::kGreater:
          return DatumStoreInt64(*lhs > *rhs);

        case BinaryFunction::kEqual:
          return DatumStoreInt64(*lhs == *rhs);

        case BinaryFunction::kNotEqual:
          return DatumStoreInt64(*lhs != *rhs);

        case BinaryFunction::kLessOrEqual:
          return DatumStoreInt64(*lhs <= *rhs);

        case BinaryFunction::kGreaterOrEqual:
          return DatumStoreInt64(*lhs >= *rhs);
      }
    }
  }

  throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": unknown expression type " +
                           std::to_string(static_cast<int>(expr->expr_type)));
}

}  // namespace db::expr
