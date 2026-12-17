#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace db::concurrency {

class RWLock {
 public:
  using TransactionId = uint64_t;

  enum class Type { kRead, kWrite };
  using Holders = std::vector<std::pair<TransactionId, Type>>;
  using Waiters = Holders;

  bool RequestLock(TransactionId, Type);
  // Returns only the waiters granted the lock by this release, in FIFO order.
  std::vector<TransactionId> ReleaseLock(TransactionId);
  bool Empty() const;

  Holders CurrentHolders() const;
  Waiters CurrentWaiters() const;

  void CancelWaiter(TransactionId);

 private:
  std::deque<std::pair<TransactionId, Type>> holders_;
  std::deque<std::pair<TransactionId, Type>> waiters_;
  bool exclusive_on = false;
};

std::shared_ptr<RWLock> MakeRWLock();

namespace debug {

std::string ToString(RWLock::TransactionId tx_id);
std::string ToString(const RWLock& rw_lock);

}  // namespace debug

}  // namespace db::concurrency