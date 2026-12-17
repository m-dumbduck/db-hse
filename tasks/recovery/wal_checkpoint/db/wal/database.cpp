#include "db/wal/database.h"

#include <stdexcept>
#include <utility>

#include "db/common/macro.h"

namespace db {

Database::Database(std::shared_ptr<IDatabaseCache> cache, std::shared_ptr<IPersistentStorage> storage,
                   const std::string& wal_file, std::shared_ptr<ILogRecordMarshaller> marshaller)
    : cache_(std::move(cache)),
      storage_(std::move(storage)),
      marshaller_(std::move(marshaller)),
      stable_log_(wal_file) {
  if (cache_ == nullptr || storage_ == nullptr || marshaller_ == nullptr) {
    throw std::invalid_argument("Database dependencies must not be null");
  }
  Recover();
}

void Database::Begin(const TransactionId& tx_id) {
  Lsn lsn = next_lsn_++;
  transactions_[tx_id] = {lsn, {}};
  log_buffer_.Append(BeginRecord{lsn, tx_id});
}

std::optional<Value> Database::Get(const TransactionId& tx_id, const Key& key) {
  return ReadValue(key);
}

void Database::Update(const TransactionId& tx_id, const Key& key, const Value& value) {
  Write(tx_id, key, value);
}

void Database::Delete(const TransactionId& tx_id, const Key& key) {
  Write(tx_id, key, std::nullopt);
}

void Database::Commit(const TransactionId& tx_id) {
  log_buffer_.Append(CommitRecord{next_lsn_++, tx_id});
  log_buffer_.Flush(stable_log_, *marshaller_);
  transactions_.erase(tx_id);
}

void Database::Abort(const TransactionId& tx_id) {
  auto& transaction = Active(tx_id);
  for (auto change = transaction.changes.rbegin(); change != transaction.changes.rend(); change++) {
    CompensationRecord compensation{next_lsn_++, tx_id, change->lsn, change->key, change->old_value};
    log_buffer_.Append(compensation);
    WriteToCache(compensation.key, compensation.value, compensation.lsn);
  }
  FlushCache();
  log_buffer_.Append(AbortRecord{next_lsn_++, tx_id});
  log_buffer_.Flush(stable_log_, *marshaller_);
  transactions_.erase(tx_id);
}

void Database::Checkpoint() {
  Lsn begin_lsn = next_lsn_++;
  log_buffer_.Append(BeginCheckpointRecord{begin_lsn});
  log_buffer_.Flush(stable_log_, *marshaller_);

  std::map<TransactionId, Lsn> active;
  for (const auto& [tx_id, transaction] : transactions_) {
    active[tx_id] = transaction.begin_lsn;
  }
  log_buffer_.Append(CheckpointRecord{next_lsn_++, begin_lsn, active, dirty_keys_});
  log_buffer_.Flush(stable_log_, *marshaller_);
}

Database::Transaction& Database::Active(const TransactionId& tx_id) {
  return transactions_[tx_id];
}

std::optional<Value> Database::ReadValue(const Key& key) const {
  auto cached = cache_->Lookup(key);
  if (cached.status != CacheLookupStatus::kMiss) {
    return cached.value;
  }
  return storage_->Get(key);
}

void Database::Write(const TransactionId& tx_id, const Key& key, const std::optional<Value>& value) {
  auto& transaction = Active(tx_id);
  ChangeRecord change{next_lsn_++, tx_id, key, ReadValue(key), value};
  log_buffer_.Append(change);
  transaction.changes.push_back(change);
  WriteToCache(key, value, change.lsn);
}

void Database::WriteToCache(const Key& key, const std::optional<Value>& value, Lsn lsn) {
  bool written;
  if (value) {
    written = cache_->Put(key, value.value());
  } else {
    written = cache_->Delete(key);
  }
  if (!written) {
    FlushCache();
    if (value) {
      cache_->Put(key, value.value());
    } else {
      cache_->Delete(key);
    }
  }
  if (dirty_keys_.find(key) == dirty_keys_.end()) {
    dirty_keys_[key] = lsn;
  }
}

void Database::FlushCache() {
  log_buffer_.Flush(stable_log_, *marshaller_);
  cache_->Flush(storage_);
  dirty_keys_.clear();
}


}  // namespace db
