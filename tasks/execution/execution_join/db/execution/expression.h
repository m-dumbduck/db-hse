#pragma once

#include <memory>
#include <optional>

#include "db/plan/expression.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"

namespace db::expr {

using Value = std::optional<Datum>;

Value Evaluate(const std::shared_ptr<expr::Expression>& expr, const Tuple& tuple);

}  // namespace db::expr
