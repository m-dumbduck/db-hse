#include "db/access/columnar/stats_filter.h"

#include "db/common/macro.h"

namespace db::stats_filter {

Match Evaluate(const Predicate& predicate, const IStatsGetter& stats) { THROW_NOT_IMPLEMENTED; }

}  // namespace db::stats_filter
