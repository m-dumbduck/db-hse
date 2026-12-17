#include "db/concurrency/lock/lock_manager.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

#include "db/common/macro.h"
#include "db/concurrency/lock/rw_lock.h"

namespace db::concurrency {

LockManager::Response LockManager::RequestLock(ElementId element_id, TransactionId tx_id, Type type) {
  THROW_NOT_IMPLEMENTED;
}

LockManager::Holders LockManager::CurrentHolders(ElementId element_id) const { THROW_NOT_IMPLEMENTED; }

LockManager::Waiters LockManager::CurrentWaiters(ElementId element_id) const { THROW_NOT_IMPLEMENTED; }

LockManager::State LockManager::CurrentState() const { THROW_NOT_IMPLEMENTED; }

void LockManager::StartTransaction(TransactionId tx_id) { THROW_NOT_IMPLEMENTED; }

std::vector<LockManager::TransactionId> LockManager::EndTransaction(TransactionId tx_id) { THROW_NOT_IMPLEMENTED; }

std::shared_ptr<LockManager> MakeLockManager() { return std::make_shared<LockManager>(); }

namespace debug {

std::string ToString(const LockManager& lock_manager) {
  std::stringstream ss;
  for (const auto& [element_id, holders] : lock_manager.CurrentState()) {
    ss << "Element " << static_cast<int>(element_id[0]) << ":\n";
    ss << "Holders = [";
    {
      bool first = true;
      for (const auto& [tx_id, type] : holders) {
        if (!first) {
          ss << ", ";
        }
        ss << debug::ToString(tx_id) << "(" << (type == LockManager::Type::kWrite ? "write" : "read") << ")";
        first = false;
      }
      ss << "]\n";
    }
    {
      ss << "Waiters = [";
      bool first = true;
      for (const auto& [tx_id, type] : lock_manager.CurrentWaiters(element_id)) {
        if (!first) {
          ss << ", ";
        }
        ss << debug::ToString(tx_id) << "(" << (type == LockManager::Type::kWrite ? "write" : "read") << ")";
        first = false;
      }
      ss << "]";
      ss << std::endl;
    }
  }
  return ss.str();
}
}  // namespace debug

}  // namespace db::concurrency
