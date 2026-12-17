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

void Database::Begin(const TransactionId& tx_id) { THROW_NOT_IMPLEMENTED; }

std::optional<Value> Database::Get(const TransactionId& tx_id, const Key& key) { THROW_NOT_IMPLEMENTED; }

void Database::Update(const TransactionId& tx_id, const Key& key, const Value& value) { THROW_NOT_IMPLEMENTED; }

void Database::Delete(const TransactionId& tx_id, const Key& key) { THROW_NOT_IMPLEMENTED; }

void Database::Commit(const TransactionId& tx_id) { THROW_NOT_IMPLEMENTED; }

void Database::Abort(const TransactionId& tx_id) { THROW_NOT_IMPLEMENTED; }

void Database::Checkpoint() { THROW_NOT_IMPLEMENTED; }

Database::Transaction& Database::Active(const TransactionId& tx_id) { THROW_NOT_IMPLEMENTED; }

std::optional<Value> Database::ReadValue(const Key& key) const { THROW_NOT_IMPLEMENTED; }

void Database::Write(const TransactionId& tx_id, const Key& key, const std::optional<Value>& value) {
  THROW_NOT_IMPLEMENTED;
}

void Database::WriteToCache(const Key& key, const std::optional<Value>& value) { THROW_NOT_IMPLEMENTED; }

void Database::FlushCache() { THROW_NOT_IMPLEMENTED; }

}  // namespace db
