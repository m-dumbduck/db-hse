#include "db/concurrency/view_equivalence.h"

#include <cstddef>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency {

bool AreViewEquivalent(const Schedule& lhs, const Schedule& rhs) { THROW_NOT_IMPLEMENTED; }

}  // namespace db::concurrency
