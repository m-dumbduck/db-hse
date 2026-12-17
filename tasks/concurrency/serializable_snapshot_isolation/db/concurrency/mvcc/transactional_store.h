#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>
#include <set>

namespace db::concurrency {

using TransactionId = uint64_t;
using Timestamp = uint64_t;
using Key = std::vector<uint8_t>;
using Value = std::vector<uint8_t>;

enum class CommitResult {
  kCommitted,
  kWriteConflict,
  kSerializationFailure,  // Only for Serializable Snapshot Isolation
};

class TransactionalStore {
 public:
  explicit TransactionalStore(std::map<Key, Value> initial_data = {});

  TransactionId Begin();

  std::optional<Value> Read(TransactionId transaction_id, const Key& key);

  void Write(TransactionId transaction_id, Key key, Value value);
  void Delete(TransactionId transaction_id, Key key);

  CommitResult Commit(TransactionId transaction_id);
  void Abort(TransactionId transaction_id);

 private:
  enum class TransactionState {
    kActive,
    kCommitted,
    kAborted,
  };

  struct Version {
    Timestamp commit_ts;
    TransactionId writer;
    std::optional<Value> value;
  };

  struct Transaction {
    Timestamp start_ts;
    std::optional<Timestamp> finish_ts;
    TransactionState state;
    TransactionId tx_id;
    std::map<Key, std::optional<Value>> writes;
    bool ok = true;
    std::set<Key> reads;
    std::set<TransactionId> g_in;
    std::set<TransactionId> g_out;
  };

  std::map<Key, std::vector<Version>> versions_;
  std::map<TransactionId, Transaction> transactions_;
  Timestamp clock_ = 0;
  TransactionId next_id_ = 1;

  bool AddEdge(Transaction&, Transaction&);
};

}  // namespace db::concurrency
