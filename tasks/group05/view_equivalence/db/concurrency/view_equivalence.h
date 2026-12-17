#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace db::concurrency {

struct Operation {
  enum class Type { kRead, kWrite };

  Type type;
  uint64_t transaction_id;
  std::string item;
};

using Schedule = std::vector<Operation>;

bool AreViewEquivalent(const Schedule& lhs, const Schedule& rhs);

}  // namespace db::concurrency
