#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace db::concurrency::occ {

using TransactionId = uint64_t;
using Timestamp = uint64_t;
using Key = std::vector<uint8_t>;
using Value = std::vector<uint8_t>;

enum class ValidationMode {
  kBackward,
  kForward,
};

enum class CommitStatus {
  kCommitted,
  kConflict,
};

struct Conflict {
  TransactionId transaction_id;
  Key key;

  bool operator==(const Conflict&) const = default;
};

struct CommitResult {
  CommitStatus status;
  std::optional<Conflict> conflict;

  bool operator==(const CommitResult&) const = default;
};

class GarbageCollectionNotSupported : public std::logic_error {
 public:
  GarbageCollectionNotSupported()
      : std::logic_error("commit history garbage collection is not supported by forward OCC") {}
};

class OccStore {
 public:
  explicit OccStore(ValidationMode mode, std::map<Key, Value> initial_data = {});

  TransactionId Begin();

  std::optional<Value> Read(TransactionId transaction_id, const Key& key);
  void Write(TransactionId transaction_id, Key key, Value value);
  void Delete(TransactionId transaction_id, Key key);

  CommitResult Commit(TransactionId transaction_id);
  void Abort(TransactionId transaction_id);

  // Forward OCC hasn't commit history and throws GarbageCollectionNotSupported.
  size_t CollectGarbage();

 private:
  struct Transaction {
    Timestamp start_ts;
    std::set<Key> read_set;
    std::map<Key, std::optional<Value>> write_set;
  };

  struct CommitRecord {
    Timestamp commit_ts;
    TransactionId transaction_id;
    std::set<Key> keys;
  };

  std::optional<Conflict> FindConflict(TransactionId, const Transaction&) const;

  ValidationMode mode_;
  std::map<Key, Value> committed_;
  std::map<TransactionId, Transaction> active_;
  std::deque<CommitRecord> history_;
  Timestamp clock_ = 0;
  TransactionId next_id_ = 0;

};

}  // namespace db::concurrency::occ
