#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "db/concurrency/lock/rw_lock.h"

namespace db::concurrency {

class LockManager {
 public:
  using TransactionId = RWLock::TransactionId;
  using Holders = RWLock::Holders;
  using Waiters = RWLock::Holders;
  using Type = RWLock::Type;

  using ElementId = std::vector<uint8_t>;

  using State = std::map<ElementId, Holders>;

  enum class Response { kAcquired, kWait, kAborted };

  Response RequestLock(ElementId, TransactionId, Type);

  Holders CurrentHolders(ElementId) const;
  Waiters CurrentWaiters(ElementId) const;
  bool IsHolder(ElementId, TransactionId) const;

  State CurrentState() const;

  void StartTransaction(TransactionId);
  std::vector<TransactionId> EndTransaction(TransactionId);

 private:
  struct LockRequest {
    ElementId element_id;
    Type type;
    std::shared_ptr<RWLock> lock;
  };

  struct Transaction {
    TransactionId tx_id;
    std::vector<LockRequest> locks;
  };
  
  void Dfs(TransactionId, std::unordered_map<TransactionId, uint64_t>&, bool&);

  bool CheckAcyclic();

  std::map<ElementId, std::shared_ptr<RWLock>> locks_;
  std::unordered_map<TransactionId, Transaction> transactions_;
};

std::shared_ptr<LockManager> MakeLockManager();

namespace debug {

std::string ToString(const LockManager& state);

}

}  // namespace db::concurrency
