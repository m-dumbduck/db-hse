#include "db/concurrency/lock/rw_lock.h"

#include <algorithm>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <variant>

#include "db/common/macro.h"

namespace db::concurrency {

bool RWLock::RequestLock(TransactionId id, Type type) {
  waiters_.emplace_back(id, type);
  if (waiters_.size() == 1 && !exclusive_on && (type == Type::kRead || holders_.empty())) {
    holders_.emplace_back(id, type);
    exclusive_on = type == Type::kWrite;
    waiters_.pop_back();
  }
  return waiters_.empty() || waiters_.back().first != id;
}

RWLock::Holders RWLock::CurrentHolders() const {
  Holders holders = Holders(holders_.begin(), holders_.end());
  std::sort(holders.begin(), holders.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  return holders;
}

RWLock::Holders RWLock::CurrentWaiters() const {
  Holders waiters = Holders(waiters_.begin(), waiters_.end());
  std::sort(waiters.begin(), waiters.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  return waiters;
}

std::vector<RWLock::TransactionId> RWLock::ReleaseLock(TransactionId id) {
  Type type;
  for (uint64_t i = 0; i < holders_.size(); i++) {
    if (holders_[i].first == id) {
      type = holders_[i].second;
      holders_.erase(holders_.begin() + i);
      break;
    }
  }
  if (type == Type::kWrite) {
    exclusive_on = false;
  }
  if (waiters_.empty()) {
    return {};
  }
  if (waiters_.front().second == Type::kRead) {
    std::vector<TransactionId> granted;
    while (!waiters_.empty() && waiters_.front().second == Type::kRead) {
      holders_.push_back(waiters_.front());
      granted.push_back(waiters_.front().first);
      waiters_.pop_front();
    }
    return granted;
  } else if (holders_.empty()) {
    holders_.push_back(waiters_.front());
    waiters_.pop_front();
    exclusive_on = true;
    return {holders_.back().first};
  }
  return std::vector<TransactionId>();
}

void RWLock::CancelWaiter(TransactionId id) {
  for (uint64_t i = 0; i < waiters_.size(); i++) {
    if (waiters_[i].first == id) {
      waiters_.erase(waiters_.begin() + i);
      break;
    }
  }
}

bool RWLock::Empty() const { return holders_.empty() && waiters_.empty(); }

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