#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <variant>
#include <vector>

namespace db {

using TransactionId = std::vector<uint8_t>;
using Key = std::vector<uint8_t>;
using Value = std::vector<uint8_t>;
using Lsn = uint64_t;

struct BeginRecord {
  Lsn lsn;
  TransactionId tx_id;

  bool operator==(const BeginRecord&) const = default;
};

struct ChangeRecord {
  Lsn lsn;
  TransactionId tx_id;
  Key key;
  std::optional<Value> old_value;
  std::optional<Value> new_value;

  bool operator==(const ChangeRecord&) const = default;
};

struct CommitRecord {
  Lsn lsn;
  TransactionId tx_id;

  bool operator==(const CommitRecord&) const = default;
};

struct AbortRecord {
  Lsn lsn;
  TransactionId tx_id;

  bool operator==(const AbortRecord&) const = default;
};

// Used from wal_checkpoint task.
struct BeginCheckpointRecord {
  Lsn lsn;

  bool operator==(const BeginCheckpointRecord&) const = default;
};

// Used from wal_checkpoint task.
// The snapshot is taken without forcing the cache or finishing active transactions.
struct CheckpointRecord {
  Lsn lsn;
  Lsn begin_lsn;
  std::map<TransactionId, Lsn> active_transactions;
  std::map<Key, Lsn> dirty_keys;

  bool operator==(const CheckpointRecord&) const = default;
};

// Used from wal_checkpoint task.
struct CompensationRecord {
  Lsn lsn;
  TransactionId tx_id;
  Lsn undone_lsn;
  Key key;
  std::optional<Value> value;

  bool operator==(const CompensationRecord&) const = default;
};

using LogRecord = std::variant<BeginRecord, ChangeRecord, CommitRecord, AbortRecord, BeginCheckpointRecord,
                               CheckpointRecord, CompensationRecord>;

}  // namespace db
