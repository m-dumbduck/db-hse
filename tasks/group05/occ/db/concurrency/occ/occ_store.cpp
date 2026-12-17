#include "db/concurrency/occ/occ_store.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "db/common/macro.h"

namespace db::concurrency::occ {

OccStore::OccStore(ValidationMode mode, std::map<Key, Value> initial_data) : mode_(mode) { THROW_NOT_IMPLEMENTED; }

TransactionId OccStore::Begin() { THROW_NOT_IMPLEMENTED; }

std::optional<Value> OccStore::Read(TransactionId transaction_id, const Key& key) { THROW_NOT_IMPLEMENTED; }

void OccStore::Write(TransactionId transaction_id, Key key, Value value) { THROW_NOT_IMPLEMENTED; }

void OccStore::Delete(TransactionId transaction_id, Key key) { THROW_NOT_IMPLEMENTED; }

CommitResult OccStore::Commit(TransactionId transaction_id) { THROW_NOT_IMPLEMENTED; }

void OccStore::Abort(TransactionId transaction_id) { THROW_NOT_IMPLEMENTED; }

size_t OccStore::CollectGarbage() {
  if (mode_ == ValidationMode::kForward) {
    throw GarbageCollectionNotSupported();
  }

  THROW_NOT_IMPLEMENTED;
}

}  // namespace db::concurrency::occ
