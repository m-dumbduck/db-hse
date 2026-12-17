#include "db/concurrency/mvcc/transactional_store.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency {

TransactionalStore::TransactionalStore(std::map<Key, Value> initial_data) { THROW_NOT_IMPLEMENTED; }

TransactionId TransactionalStore::Begin() { THROW_NOT_IMPLEMENTED; }

std::optional<Value> TransactionalStore::Read(TransactionId transaction_id, const Key& key) { THROW_NOT_IMPLEMENTED; }

void TransactionalStore::Write(TransactionId transaction_id, Key key, Value value) { THROW_NOT_IMPLEMENTED; }

void TransactionalStore::Delete(TransactionId transaction_id, Key key) { THROW_NOT_IMPLEMENTED; }

CommitResult TransactionalStore::Commit(TransactionId transaction_id) { THROW_NOT_IMPLEMENTED; }

void TransactionalStore::Abort(TransactionId transaction_id) { THROW_NOT_IMPLEMENTED; }

}  // namespace db::concurrency
