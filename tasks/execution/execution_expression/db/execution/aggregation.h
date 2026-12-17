#pragma once

#include <memory>
#include <optional>

#include "db/plan/expression.h"
#include "db/types/datum.h"

namespace db::exec {

class IAggregateState {
 public:
  virtual ~IAggregateState() = default;

  virtual void Update(const Datum& value) = 0;

  virtual std::optional<Datum> GetResult() const = 0;
};

std::unique_ptr<IAggregateState> CreateAggregateState(db::expr::AggregateFunction func);

}  // namespace db::exec
