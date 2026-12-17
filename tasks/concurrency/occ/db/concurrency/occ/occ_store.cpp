#include "db/concurrency/occ/occ_store.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency::occ {

OccStore::OccStore(ValidationMode mode, std::map<Key, Value> initial_data) : mode_(mode), committed_(std::move(initial_data)) {
}

TransactionId OccStore::Begin() {
  TransactionId transaction_id = next_id_++;
  active_.emplace(transaction_id, Transaction{clock_++, {}, {}});
  return transaction_id;
}

std::optional<Value> OccStore::Read(TransactionId transaction_id, const Key& key) {
  auto& transaction = active_[transaction_id];
  auto local = transaction.write_set.find(key);
  if (local != transaction.write_set.end()) {
    return local->second;
  }
  transaction.read_set.insert(key);
  auto committed = committed_.find(key);
  if (committed == committed_.end()) {
    return std::nullopt;
  }
  return committed->second;
}

void OccStore::Write(TransactionId transaction_id, Key key, Value value) {
  active_[transaction_id].write_set[key] = value;
}

void OccStore::Delete(TransactionId transaction_id, Key key) {
  active_[transaction_id].write_set[key] = std::nullopt;
}

std::optional<Conflict> OccStore::FindConflict(TransactionId transaction_id, const Transaction& transaction) const {
  if (mode_ == ValidationMode::kBackward) {
    for (const auto& record : history_) {
      if (record.commit_ts <= transaction.start_ts) {
        continue;
      }
      for (const auto& key : record.keys) {
        if (transaction.read_set.contains(key)) {
          return Conflict{record.transaction_id, key};
        }
      }
    }
    return std::nullopt;
  }

  for (const auto& [other_id, other] : active_) {
    if (other_id == transaction_id) {
      continue;
    }
    for (const auto& change : transaction.write_set) {
      if (other.read_set.contains(change.first)) {
        return Conflict{other_id, change.first};
      }
    }
  }
  return std::nullopt;
}

CommitResult OccStore::Commit(TransactionId transaction_id) {
  const auto& transaction = active_[transaction_id];
  auto conflict = FindConflict(transaction_id, transaction);
  if (conflict) {
    active_.erase(transaction_id);
    return {CommitStatus::kConflict, conflict};
  }

  if (mode_ == ValidationMode::kBackward && !transaction.write_set.empty()) {
    CommitRecord record{clock_++, transaction_id, {}};
    for (const auto& change : transaction.write_set) {
      record.keys.insert(change.first);
    }
    history_.push_back(record);
  }

  for (const auto& [key, value] : transaction.write_set) {
    if (value) {
      committed_[key] = value.value();
    } else {
      committed_.erase(key);
    }
  }
  active_.erase(transaction_id);
  return {CommitStatus::kCommitted, std::nullopt};
}

void OccStore::Abort(TransactionId transaction_id) {
  if (active_.find(transaction_id) == active_.end()) {
    throw std::logic_error("no such transaction");
  }
  active_.erase(transaction_id);
}

size_t OccStore::CollectGarbage() {
  if (mode_ == ValidationMode::kForward) {
    throw GarbageCollectionNotSupported();
  }

  if (active_.empty()) {
    size_t removed = history_.size();
    history_.clear();
    return removed;
  }

  Timestamp oldest = std::numeric_limits<Timestamp>::max();
  for (const auto& [id, transaction] : active_) {
    oldest = std::min(oldest, transaction.start_ts);
  }

  size_t removed = 0;
  while (!history_.empty() && history_.front().commit_ts < oldest) {
    history_.pop_front();
    removed++;
  }
  return removed;
}

}  // namespace db::concurrency::occ
