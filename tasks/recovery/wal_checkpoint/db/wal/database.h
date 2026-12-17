#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "db/wal/log_buffer.h"
#include "db/wal/log_record_marshaller.h"
#include "db/wal/stable_log.h"
#include "db/wal/storage.h"
#include "db/wal/types.h"

namespace db {

class Database {
 public:
  Database(std::shared_ptr<IDatabaseCache> cache, std::shared_ptr<IPersistentStorage> storage,
           const std::string& wal_file, std::shared_ptr<ILogRecordMarshaller> marshaller);

  void Begin(const TransactionId& tx_id);
  std::optional<Value> Get(const TransactionId& tx_id, const Key& key);
  void Update(const TransactionId& tx_id, const Key& key, const Value& value);
  void Delete(const TransactionId& tx_id, const Key& key);
  void Commit(const TransactionId& tx_id);
  void Abort(const TransactionId& tx_id);
  void Checkpoint();

 private:
  struct Transaction {
    Lsn begin_lsn;
    std::vector<ChangeRecord> changes;
  };

  void Recover();
  void BasicRecover(const std::vector<LogRecord>& records);
  void RecoverFromCheckpoint(const std::vector<LogRecord>& records, uint64_t checkpoint_index);
  Transaction& Active(const TransactionId& tx_id);
  std::optional<Value> ReadValue(const Key& key) const;
  void Write(const TransactionId& tx_id, const Key& key, const std::optional<Value>& value);
  void WriteToCache(const Key& key, const std::optional<Value>& value, Lsn lsn);
  void FlushCache();

  std::shared_ptr<IDatabaseCache> cache_;
  std::shared_ptr<IPersistentStorage> storage_;
  std::shared_ptr<ILogRecordMarshaller> marshaller_;
  StableLog stable_log_;
  LogBuffer log_buffer_;
  std::map<TransactionId, Transaction> transactions_;
  Lsn next_lsn_ = 0;
  std::map<Key, Lsn> dirty_keys_;
};

}  // namespace db
