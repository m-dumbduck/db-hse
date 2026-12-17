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
  if (locks_.find(element_id) == locks_.end()) {
    locks_[element_id] = MakeRWLock();
  }
  transactions_[tx_id].locks.emplace_back(element_id, type, locks_[element_id]);
  bool lock_answer = locks_[element_id]->RequestLock(tx_id, type);
  bool cycle = CheckAcyclic();
  if (cycle) {
    locks_[element_id]->CancelWaiter(tx_id);
    transactions_[tx_id].locks.pop_back();
    return Response::kAborted;
  }
  if (lock_answer) {
    return Response::kAcquired;
  }
  return Response::kWait;
}

bool LockManager::IsHolder(ElementId element_id, TransactionId tx_id) const {
  auto holders = CurrentHolders(element_id);
  for (const auto& [holder_id, holder_type] : holders) {
    if (holder_id == tx_id) {
      return true;
    }
  }
  return false;
}

void LockManager::Dfs(TransactionId tx_id, std::unordered_map<TransactionId, uint64_t>& used, bool& cycle) {
  if (cycle) {
    return;
  }
  used[tx_id] = 1;
  for (const auto& [element_id, type, lock] : transactions_[tx_id].locks) {
    auto waiters = lock->CurrentWaiters();
    bool is_waiter = false;
    for (const auto& [waiter_tx_id, waiter_type] : waiters) {
      if (waiter_tx_id == tx_id) {
        is_waiter = true;
        break;
      }
    }
    if (is_waiter) {
      continue;
    }
    for (const auto& [waiter_tx_id, waiter_type] : waiters) {
      if (used[waiter_tx_id] == 2) {
        continue;
      }
      if (used[waiter_tx_id] == 1) {
        cycle = true;
      }
      Dfs(waiter_tx_id, used, cycle);
    }
  }
  used[tx_id] = 2;
}

bool LockManager::CheckAcyclic() {
  std::unordered_map<TransactionId, uint64_t> used;
  bool cycle = false;
  for (const auto& [tx_id, transaction] : transactions_) {
    if (used[tx_id] == 0) {
      Dfs(tx_id, used, cycle);
    }
  }
  return cycle;
}

LockManager::Holders LockManager::CurrentHolders(ElementId element_id) const {
  auto it = locks_.find(element_id);
  if (it == locks_.end()) {
    return {};
  }
  return it->second->CurrentHolders();
}

LockManager::Waiters LockManager::CurrentWaiters(ElementId element_id) const {
  auto it = locks_.find(element_id);
  if (it == locks_.end()) {
    return {};
  }
  return it->second->CurrentWaiters();
}

LockManager::State LockManager::CurrentState() const {
  State state;
  for (const auto& [element_id, lock] : locks_) {
    state[element_id] = lock->CurrentHolders();
  }
  return state;
}

void LockManager::StartTransaction(TransactionId tx_id) {
  transactions_[tx_id] = Transaction{tx_id, {}};
}

std::vector<LockManager::TransactionId> LockManager::EndTransaction(TransactionId tx_id) {
  std::vector<TransactionId> released;
  for (const auto& [element_id, type, lock] : transactions_[tx_id].locks) {
    auto released_tx_ids = lock->ReleaseLock(tx_id);
    std::move(released_tx_ids.begin(), released_tx_ids.end(), std::back_inserter(released));
    if (lock->CurrentHolders().empty() && lock->CurrentWaiters().empty()) {
      locks_.erase(element_id);
    }
  }
  transactions_.erase(tx_id);
  return released;
}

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
