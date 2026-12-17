#include "db/execution/aggregation.h"

#include <stdexcept>

#include "db/common/macro.h"

namespace db::exec {

namespace {

class AggregateState : public IAggregateState {
 public:
  explicit AggregateState(expr::AggregateFunction function) : function_(function) {
  }

  void Update(const Datum& value) override {
    switch (function_) {
      case expr::AggregateFunction::kCount:
        count_++;
        return;

      case expr::AggregateFunction::kSum:
      case expr::AggregateFunction::kAvg:
        sum_ += DatumLoadInt64(value);
        count_++;
        return;

      case expr::AggregateFunction::kMin:
        if (!extreme_ || value < *extreme_) {
          extreme_ = value;
        }
        return;

      case expr::AggregateFunction::kMax:
        if (!extreme_ || value > *extreme_) {
          extreme_ = value;
        }
        return;
    }
  }

  std::optional<Datum> GetResult() const override {
    switch (function_) {
      case expr::AggregateFunction::kCount:
        return DatumStoreInt64(count_);

      case expr::AggregateFunction::kSum:
        if (count_ == 0) {
          return std::nullopt;
        }
        return DatumStoreInt64(sum_);

      case expr::AggregateFunction::kAvg:
        if (count_ == 0) {
          return std::nullopt;
        }
        return DatumStoreInt64(sum_ / count_);

      case expr::AggregateFunction::kMin:
      case expr::AggregateFunction::kMax:
        return extreme_;
    }
  }

 private:
  expr::AggregateFunction function_;
  int64_t count_ = 0;
  int64_t sum_ = 0;
  std::optional<Datum> extreme_;
};

}

std::unique_ptr<IAggregateState> CreateAggregateState(db::expr::AggregateFunction func) {
  return std::make_unique<AggregateState>(func);
}

}  // namespace db::exec
