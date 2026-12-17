#include "db/concurrency/ollp/ollp.h"

#include <exception>
#include <map>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency::ollp {

coro::Task<void> Executor::Run(Body body) {
  THROW_NOT_IMPLEMENTED;
  co_return;
}

Executor::Statistics Executor::GetStatistics() const { THROW_NOT_IMPLEMENTED; }

}  // namespace db::concurrency::ollp
