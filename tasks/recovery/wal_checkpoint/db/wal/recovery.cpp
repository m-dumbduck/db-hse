#include <algorithm>
#include <set>
#include <stdexcept>

#include "db/wal/database.h"

namespace db {

namespace {

Lsn GetLsn(const LogRecord& record) {
  return std::visit([](const auto& specific_record) { return specific_record.lsn; }, record);
}

enum class State {
  kActive,
  kCommitted,
  kAborted,
};

}  // namespace

void Database::Recover() {
  auto records = marshaller_->Deserialize(stable_log_.ReadAll());

  uint64_t checkpoint_index = records.size();
  for (uint64_t i = 0; i < records.size(); i++) {
    auto checkpoint = std::get_if<CheckpointRecord>(&records[i]);
    if (checkpoint) {
      checkpoint_index = i;
    }
  }

  if (checkpoint_index == records.size()) {
    BasicRecover(records);
  } else {
    next_lsn_ = GetLsn(records.back()) + 1;
    RecoverFromCheckpoint(records, checkpoint_index);
  }
}

void Database::BasicRecover(const std::vector<LogRecord>& records) {
  std::map<TransactionId, uint64_t> active;
  std::vector<State> states;
  std::vector<uint64_t> operations(records.size());

  for (uint64_t i = 0; i < records.size(); i++) {
    auto begin = std::get_if<BeginRecord>(&records[i]);
    if (begin) {
      active[begin->tx_id] = states.size();
      states.push_back(State::kActive);
    }
    auto change = std::get_if<ChangeRecord>(&records[i]);
    if (change) {
      operations[i] = active[change->tx_id];
    }
    auto commit = std::get_if<CommitRecord>(&records[i]);
    if (commit) {
      states[active[commit->tx_id]] = State::kCommitted;
      active.erase(commit->tx_id);
    }
    auto abort = std::get_if<AbortRecord>(&records[i]);
    if (abort) {
      states[active[abort->tx_id]] = State::kAborted;
      active.erase(abort->tx_id);
    }
  }

  for (uint64_t i = 0; i < records.size(); i++) {
    auto change = std::get_if<ChangeRecord>(&records[i]);
    if (change && states[operations[i]] == State::kCommitted) {
      WriteToCache(change->key, change->new_value, change->lsn);
    }
  }

  for (uint64_t i = records.size(); i > 0; i--) {
    auto change = std::get_if<ChangeRecord>(&records[i - 1]);
    if (change && states[operations[i - 1]] == State::kActive) {
      WriteToCache(change->key, change->old_value, change->lsn);
    }
  }

  FlushCache();
  stable_log_.Truncate();
}

void Database::RecoverFromCheckpoint(const std::vector<LogRecord>& records, uint64_t checkpoint_index) {
  const auto& checkpoint = std::get<CheckpointRecord>(records[checkpoint_index]);

  auto active = checkpoint.active_transactions;
  auto dirty = checkpoint.dirty_keys;

  for (uint64_t i = checkpoint_index + 1; i < records.size(); i++) {
    auto begin = std::get_if<BeginRecord>(&records[i]);
    if (begin) {
      active[begin->tx_id] = begin->lsn;
    }
    auto change = std::get_if<ChangeRecord>(&records[i]);
    if (change && dirty.find(change->key) == dirty.end()) {
      dirty[change->key] = change->lsn;
    }
    auto compensation = std::get_if<CompensationRecord>(&records[i]);
    if (compensation && dirty.find(compensation->key) == dirty.end()) {
      dirty[compensation->key] = compensation->lsn;
    }
    auto commit = std::get_if<CommitRecord>(&records[i]);
    if (commit) {
      active.erase(commit->tx_id);
    }
    auto abort = std::get_if<AbortRecord>(&records[i]);
    if (abort) {
      active.erase(abort->tx_id);
    }
  }

  Lsn redo_lsn = next_lsn_;
  for (const auto& [key, lsn] : dirty) {
    redo_lsn = std::min(redo_lsn, lsn);
  }

  for (const auto& record : records) {
    if (GetLsn(record) < redo_lsn) {
      continue;
    }
    auto change = std::get_if<ChangeRecord>(&record);
    if (change) {
      WriteToCache(change->key, change->new_value, change->lsn);
    }
    auto compensation = std::get_if<CompensationRecord>(&record);
    if (compensation) {
      WriteToCache(compensation->key, compensation->value, compensation->lsn);
    }
  }

  std::set<Lsn> undone;

  for (uint64_t i = records.size(); i > 0; i--) {
    const auto& record = records[i - 1];

    auto compensation = std::get_if<CompensationRecord>(&record);
    if (compensation) {
      undone.insert(compensation->undone_lsn);
      continue;
    }
    auto change = std::get_if<ChangeRecord>(&record);
    if (!change) {
      continue;
    }
    auto it = active.find(change->tx_id);
    if (it == active.end()) {
      continue;
    }
    if (change->lsn < it->second) {
      continue;
    }
    if (undone.contains(change->lsn)) {
      continue;
    }

    CompensationRecord undo{next_lsn_++, change->tx_id, change->lsn, change->key, change->old_value};
    log_buffer_.Append(undo);
    WriteToCache(undo.key, undo.value, undo.lsn);
  }

  FlushCache();
  for (const auto& [tx_id, begin_lsn] : active) {
    log_buffer_.Append(AbortRecord{next_lsn_++, tx_id});
  }
  log_buffer_.Flush(stable_log_, *marshaller_);
}

}  // namespace db
