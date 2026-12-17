#include "db/concurrency/lock/rw_lock.h"

#include <algorithm>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <variant>

#include "db/common/macro.h"

namespace db::concurrency {

bool RWLock::RequestLock(TransactionId id, Type type) { THROW_NOT_IMPLEMENTED; }

RWLock::Holders RWLock::CurrentHolders() const { THROW_NOT_IMPLEMENTED; }

RWLock::Holders RWLock::CurrentWaiters() const { THROW_NOT_IMPLEMENTED; }

std::vector<RWLock::TransactionId> RWLock::ReleaseLock(TransactionId id) { THROW_NOT_IMPLEMENTED; }

bool RWLock::Empty() const { THROW_NOT_IMPLEMENTED; }

std::shared_ptr<RWLock> MakeRWLock() { return std::make_shared<RWLock>(); }

namespace debug {

std::string ToString(RWLock::TransactionId tx_id) { return std::to_string(tx_id); }

std::string ToString(const RWLock& rw_lock) {
  std::stringstream ss;
  ss << "Holders = [";
  {
    bool first = true;
    for (const auto& [tx_id, type] : rw_lock.CurrentHolders()) {
      if (!first) {
        ss << ", ";
      }
      ss << debug::ToString(tx_id) << "(" << (type == RWLock::Type::kWrite ? "write" : "read") << ")";
      first = false;
    }
    ss << "]\n";
  }
  {
    ss << "Waiters = [";
    bool first = true;
    for (const auto& [tx_id, type] : rw_lock.CurrentWaiters()) {
      if (!first) {
        ss << ", ";
      }
      ss << debug::ToString(tx_id) << "(" << (type == RWLock::Type::kWrite ? "write" : "read") << ")";
      first = false;
    }
    ss << "]";
    ss << std::endl;
  }

  return ss.str();
}

}  // namespace debug

}  // namespace db::concurrency
