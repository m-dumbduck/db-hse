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
      THROW_NOT_IMPLEMENTED;
    }
  }

  throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": unknown expression type " +
                           std::to_string(static_cast<int>(expr->expr_type)));
}

}  // namespace db::expr
