#include "db/execution/aggregation.h"

#include <stdexcept>

#include "db/common/macro.h"

namespace db::exec {

std::unique_ptr<IAggregateState> CreateAggregateState(db::expr::AggregateFunction func) { THROW_NOT_IMPLEMENTED; }

}  // namespace db::exec
