#include "db/concurrency/mvcc/transactional_store.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency {

TransactionalStore::TransactionalStore(std::map<Key, Value> initial_data) {
  for (auto& [key, value] : initial_data) {
    versions_[key].emplace_back(0, 0, value);
  }
}

TransactionId TransactionalStore::Begin() {
  TransactionId transaction_id = next_id_++;
  active_[transaction_id] = {clock_++, std::nullopt, TransactionState::kActive, transaction_id, {}};
  return transaction_id;
}

std::optional<Value> TransactionalStore::Read(TransactionId transaction_id, const Key& key) {
  const auto& transaction = active_.at(transaction_id);
  auto local = transaction.writes.find(key);
  if (local != transaction.writes.end()) {
    return local->second;
  }

  auto it = versions_.find(key);
  if (it == versions_.end()) {
    return std::nullopt;
  }

  const std::vector<Version>& versions = it->second;
  for (auto version = versions.rbegin(); version != versions.rend(); version++) {
    if (version->commit_ts <= transaction.start_ts) {
      return version->value;
    }
  }
  return std::nullopt;
}

void TransactionalStore::Write(TransactionId transaction_id, Key key, Value value) {
  active_.at(transaction_id).writes[key] = value;
}

void TransactionalStore::Delete(TransactionId transaction_id, Key key) {
  active_.at(transaction_id).writes[key] = std::nullopt;
}

CommitResult TransactionalStore::Commit(TransactionId transaction_id) {
  const auto& transaction = active_.at(transaction_id);
  for (const auto& [key, value] : transaction.writes) {
    auto it = versions_.find(key);
    if (it != versions_.end() && it->second.back().commit_ts > transaction.start_ts) {
      active_.erase(transaction_id);
      return CommitResult::kWriteConflict;
    }
  }

  Timestamp commit_ts = clock_++;
  for (const auto& [key, value] : transaction.writes) {
    versions_[key].push_back(Version{commit_ts, transaction_id, value});
  }

  active_.erase(transaction_id);
  return CommitResult::kCommitted;
}

void TransactionalStore::Abort(TransactionId transaction_id) {
  if (active_.find(transaction_id) == active_.end()) {
    throw std::logic_error("Transaction not found");
  }
  active_.erase(transaction_id);
}

}  // namespace db::concurrency
