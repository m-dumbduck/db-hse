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
  transactions_[transaction_id] = {clock_++, std::nullopt, TransactionState::kActive, transaction_id, {}};
  return transaction_id;
}

std::optional<Value> TransactionalStore::Read(TransactionId transaction_id, const Key& key) {
  if (transactions_.at(transaction_id).state != TransactionState::kActive) {
    throw std::logic_error("Transaction is not active");
  }
  auto& transaction = transactions_.at(transaction_id);
  auto local = transaction.writes.find(key);
  if (local != transaction.writes.end()) {
    return local->second;
  }

  transaction.reads.insert(key);
  for (auto& [id, tx] : transactions_) {
    if (tx.state == TransactionState::kActive && tx.writes.contains(key)) {
      if (AddEdge(transaction, tx)) {
        transaction.ok = false;
      }
    }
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
  if (transactions_.at(transaction_id).state != TransactionState::kActive) {
    throw std::logic_error("Transaction is not active");
  }
  transactions_[transaction_id].writes[key] = value;
  for (auto& [id, reader] : transactions_) {
    if ((!reader.finish_ts || reader.finish_ts.value() > transactions_[transaction_id].start_ts) &&
        reader.reads.contains(key) && AddEdge(reader, transactions_[transaction_id])) {
      transactions_[transaction_id].ok = false;
    }
  }
}

void TransactionalStore::Delete(TransactionId transaction_id, Key key) {
  if (transactions_.at(transaction_id).state != TransactionState::kActive) {
    throw std::logic_error("Transaction is not active");
  }
  transactions_[transaction_id].writes[key] = std::nullopt;
  for (auto& [id, reader] : transactions_) {
    if ((!reader.finish_ts || reader.finish_ts.value() > transactions_[transaction_id].start_ts) &&
        reader.reads.contains(key) && AddEdge(reader, transactions_[transaction_id])) {
      transactions_[transaction_id].ok = false;
    }
  }
}

bool TransactionalStore::AddEdge(Transaction& reader, Transaction& writer) {
  if (reader.tx_id == writer.tx_id) {
    return false;
  }
  if (reader.g_out.find(writer.tx_id) != reader.g_out.end()) {
    return false;
  }
  reader.g_out.insert(writer.tx_id);
  writer.g_in.insert(reader.tx_id);
  return !reader.g_in.empty() || !writer.g_out.empty();
}

CommitResult TransactionalStore::Commit(TransactionId transaction_id) {
  if (transactions_.at(transaction_id).state != TransactionState::kActive) {
    throw std::logic_error("Transaction is not active");
  }
  auto& transaction = transactions_.at(transaction_id);
  for (const auto& [key, value] : transaction.writes) {
    auto it = versions_.find(key);
    if (it != versions_.end() && it->second.back().commit_ts > transaction.start_ts) {
      Abort(transaction_id);
      return CommitResult::kWriteConflict;
    }
  }
  if (!transaction.ok) {
    Abort(transaction_id);
    return CommitResult::kSerializationFailure;
  }

  Timestamp commit_ts = clock_++;
  for (const auto& [key, value] : transaction.writes) {
    versions_[key].push_back(Version{commit_ts, transaction_id, value});
  }

  transaction.finish_ts = commit_ts;
  transaction.state = TransactionState::kCommitted;
  transaction.writes.clear();
  return CommitResult::kCommitted;
}

void TransactionalStore::Abort(TransactionId transaction_id) {
    if (transactions_.at(transaction_id).state != TransactionState::kActive) {
    throw std::logic_error("Transaction is not active");
  }
  for (auto reader : transactions_[transaction_id].g_in) {
    transactions_[reader].g_out.erase(transaction_id);
  }
  for (auto writer : transactions_[transaction_id].g_out) {
    transactions_[writer].g_in.erase(transaction_id);
  }
  transactions_.erase(transaction_id);
  transactions_.erase(transaction_id);
}

}  // namespace db::concurrency
