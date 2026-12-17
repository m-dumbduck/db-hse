#include "db/concurrency/view_equivalence.h"

#include <cstddef>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency {

struct ScheduleGraph {
  std::map<uint64_t, std::map<std::string, std::optional<uint64_t>>> reads;
  std::map<std::pair<uint64_t, std::string>, std::map<std::string, std::optional<uint64_t>>> writes;
  std::map<std::string, uint64_t> last;
  bool operator==(const ScheduleGraph&) const = default;
};

ScheduleGraph BuildGraph(const Schedule& schedule) {
  ScheduleGraph graph;
  for (const auto& [type, transaction_id, item] : schedule) {
    if (type == Operation::Type::kRead) {
      auto writer = graph.last.find(item);
      graph.reads[transaction_id][item] = std::nullopt;
      if (writer != graph.last.end()) {
        graph.reads[transaction_id][item] = writer->second;
      }
      continue;
    }

    graph.writes[{transaction_id, item}] = graph.reads[transaction_id];
    graph.last[item] = transaction_id;
  }
  return graph;
}

bool AreViewEquivalent(const Schedule& lhs, const Schedule& rhs) {
    return BuildGraph(lhs) == BuildGraph(rhs);
}

}  // namespace db::concurrency
