#include "tests/utils/wal/log_record_marshaller.h"

#include <limits>
#include <stdexcept>
#include <type_traits>

namespace db::test {

class LogRecordMarshaller final : public ILogRecordMarshaller {
 public:
  std::vector<uint8_t> Serialize(const LogRecord& record) const override;
  std::vector<LogRecord> Deserialize(const std::vector<uint8_t>& data) const override;
};

namespace {

constexpr uint8_t kBeginRecord = 1;
constexpr uint8_t kChangeRecord = 2;
constexpr uint8_t kCommitRecord = 3;
constexpr uint8_t kAbortRecord = 4;
constexpr uint8_t kBeginCheckpointRecord = 5;
constexpr uint8_t kCheckpointRecord = 6;
constexpr uint8_t kCompensationRecord = 7;
constexpr uint64_t kMaxRecordSize = 1ULL << 30;

void AppendUint64(std::vector<uint8_t>& output, uint64_t value) {
  for (size_t i = 0; i < sizeof(value); ++i) {
    output.push_back(static_cast<uint8_t>(value >> (i * 8)));
  }
}

void AppendBytes(std::vector<uint8_t>& output, const std::vector<uint8_t>& value) {
  AppendUint64(output, value.size());
  output.insert(output.end(), value.begin(), value.end());
}

void AppendOptionalBytes(std::vector<uint8_t>& output, const std::optional<std::vector<uint8_t>>& value) {
  output.push_back(value.has_value() ? 1 : 0);
  if (value.has_value()) {
    AppendBytes(output, *value);
  }
}

class Reader {
 public:
  Reader(const std::vector<uint8_t>& data, size_t begin, size_t size)
      : data_(data), position_(begin), end_(begin + size) {}

  uint8_t ReadByte() {
    EnsureAvailable(1);
    return data_[position_++];
  }

  uint64_t ReadUint64() {
    EnsureAvailable(sizeof(uint64_t));
    uint64_t result = 0;
    for (size_t i = 0; i < sizeof(uint64_t); ++i) {
      result |= static_cast<uint64_t>(data_[position_++]) << (i * 8);
    }
    return result;
  }

  std::vector<uint8_t> ReadBytes() {
    const uint64_t size = ReadUint64();
    if (size > kMaxRecordSize || size > Remaining()) {
      throw std::runtime_error("Invalid byte string in WAL record");
    }
    const auto begin = data_.begin() + static_cast<std::ptrdiff_t>(position_);
    const auto end = begin + static_cast<std::ptrdiff_t>(size);
    position_ += size;
    return {begin, end};
  }

  std::optional<std::vector<uint8_t>> ReadOptionalBytes() {
    const uint8_t present = ReadByte();
    if (present == 0) {
      return std::nullopt;
    }
    if (present != 1) {
      throw std::runtime_error("Invalid optional value in WAL record");
    }
    return ReadBytes();
  }

  size_t Remaining() const { return end_ - position_; }

 private:
  void EnsureAvailable(size_t size) const {
    if (size > Remaining()) {
      throw std::runtime_error("Incomplete WAL record payload");
    }
  }

  const std::vector<uint8_t>& data_;
  size_t position_;
  size_t end_;
};

LogRecord DeserializeRecord(const std::vector<uint8_t>& data, size_t position, size_t size) {
  Reader reader(data, position, size);
  const uint8_t type = reader.ReadByte();
  const Lsn lsn = reader.ReadUint64();
  TransactionId tx_id = reader.ReadBytes();
  LogRecord result;

  if (type == kBeginRecord) {
    result = BeginRecord{.lsn = lsn, .tx_id = std::move(tx_id)};
  } else if (type == kChangeRecord) {
    ChangeRecord record{.lsn = lsn, .tx_id = std::move(tx_id)};
    record.key = reader.ReadBytes();
    record.old_value = reader.ReadOptionalBytes();
    record.new_value = reader.ReadOptionalBytes();
    result = std::move(record);
  } else if (type == kCommitRecord) {
    result = CommitRecord{.lsn = lsn, .tx_id = std::move(tx_id)};
  } else if (type == kAbortRecord) {
    result = AbortRecord{.lsn = lsn, .tx_id = std::move(tx_id)};
  } else if (type == kBeginCheckpointRecord) {
    result = BeginCheckpointRecord{.lsn = lsn};
  } else if (type == kCheckpointRecord) {
    CheckpointRecord checkpoint{.lsn = lsn, .begin_lsn = reader.ReadUint64()};
    const uint64_t active_count = reader.ReadUint64();
    if (active_count > kMaxRecordSize / 8) {
      throw std::runtime_error("Invalid transaction count in checkpoint");
    }
    for (uint64_t i = 0; i < active_count; ++i) {
      auto id = reader.ReadBytes();
      const Lsn first_lsn = reader.ReadUint64();
      checkpoint.active_transactions.emplace(std::move(id), first_lsn);
    }
    const uint64_t dirty_count = reader.ReadUint64();
    if (dirty_count > kMaxRecordSize / 8) {
      throw std::runtime_error("Invalid dirty key count in checkpoint");
    }
    for (uint64_t i = 0; i < dirty_count; ++i) {
      auto key = reader.ReadBytes();
      const Lsn rec_lsn = reader.ReadUint64();
      checkpoint.dirty_keys.emplace(std::move(key), rec_lsn);
    }
    result = std::move(checkpoint);
  } else if (type == kCompensationRecord) {
    CompensationRecord compensation{.lsn = lsn, .tx_id = std::move(tx_id), .undone_lsn = reader.ReadUint64()};
    compensation.key = reader.ReadBytes();
    compensation.value = reader.ReadOptionalBytes();
    result = std::move(compensation);
  } else {
    throw std::runtime_error("Unknown WAL record type");
  }

  if (reader.Remaining() != 0) {
    throw std::runtime_error("Trailing bytes in WAL record");
  }
  return result;
}

}  // namespace

std::vector<uint8_t> LogRecordMarshaller::Serialize(const LogRecord& record) const {
  std::vector<uint8_t> payload;
  std::visit(
      [&](const auto& specific_record) {
        using Record = std::decay_t<decltype(specific_record)>;
        if constexpr (std::is_same_v<Record, BeginRecord>) {
          payload.push_back(kBeginRecord);
        } else if constexpr (std::is_same_v<Record, ChangeRecord>) {
          payload.push_back(kChangeRecord);
        } else if constexpr (std::is_same_v<Record, CommitRecord>) {
          payload.push_back(kCommitRecord);
        } else if constexpr (std::is_same_v<Record, AbortRecord>) {
          payload.push_back(kAbortRecord);
        } else if constexpr (std::is_same_v<Record, BeginCheckpointRecord>) {
          payload.push_back(kBeginCheckpointRecord);
        } else if constexpr (std::is_same_v<Record, CheckpointRecord>) {
          payload.push_back(kCheckpointRecord);
        } else {
          payload.push_back(kCompensationRecord);
        }

        AppendUint64(payload, specific_record.lsn);
        if constexpr (std::is_same_v<Record, BeginCheckpointRecord> || std::is_same_v<Record, CheckpointRecord>) {
          AppendBytes(payload, {});
        } else {
          AppendBytes(payload, specific_record.tx_id);
        }
        if constexpr (std::is_same_v<Record, ChangeRecord>) {
          AppendBytes(payload, specific_record.key);
          AppendOptionalBytes(payload, specific_record.old_value);
          AppendOptionalBytes(payload, specific_record.new_value);
        } else if constexpr (std::is_same_v<Record, CheckpointRecord>) {
          AppendUint64(payload, specific_record.begin_lsn);
          AppendUint64(payload, specific_record.active_transactions.size());
          for (const auto& [id, first_lsn] : specific_record.active_transactions) {
            AppendBytes(payload, id);
            AppendUint64(payload, first_lsn);
          }
          AppendUint64(payload, specific_record.dirty_keys.size());
          for (const auto& [key, rec_lsn] : specific_record.dirty_keys) {
            AppendBytes(payload, key);
            AppendUint64(payload, rec_lsn);
          }
        } else if constexpr (std::is_same_v<Record, CompensationRecord>) {
          AppendUint64(payload, specific_record.undone_lsn);
          AppendBytes(payload, specific_record.key);
          AppendOptionalBytes(payload, specific_record.value);
        }
      },
      record);

  if (payload.size() > kMaxRecordSize) {
    throw std::runtime_error("WAL record is too large");
  }

  std::vector<uint8_t> result;
  result.reserve(sizeof(uint64_t) + payload.size());
  AppendUint64(result, payload.size());
  result.insert(result.end(), payload.begin(), payload.end());
  return result;
}

std::vector<LogRecord> LogRecordMarshaller::Deserialize(const std::vector<uint8_t>& data) const {
  std::vector<LogRecord> records;
  size_t position = 0;

  while (position < data.size()) {
    if (data.size() - position < sizeof(uint64_t)) {
      break;
    }

    Reader size_reader(data, position, sizeof(uint64_t));
    const uint64_t payload_size = size_reader.ReadUint64();
    if (payload_size > kMaxRecordSize) {
      throw std::runtime_error("WAL record is too large");
    }

    position += sizeof(uint64_t);
    if (payload_size > data.size() - position) {
      break;
    }

    records.push_back(DeserializeRecord(data, position, payload_size));
    position += payload_size;
  }

  return records;
}

std::shared_ptr<ILogRecordMarshaller> MakeLogRecordMarshaller() { return std::make_shared<LogRecordMarshaller>(); }

}  // namespace db::test
