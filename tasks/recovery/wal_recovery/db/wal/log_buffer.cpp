#include "db/wal/log_buffer.h"

#include "db/common/macro.h"

namespace db {

void LogBuffer::Append(LogRecord record) {
  records_.push_back(record);
}

void LogBuffer::Flush(StableLog& stable_log, const ILogRecordMarshaller& marshaller) {
  std::vector<uint8_t> data;
  for (const auto& record : records_) {
    auto bytes = marshaller.Serialize(record);
    data.insert(data.end(), bytes.begin(), bytes.end());
  }
  stable_log.Append(data);
  records_.clear();
}

}  // namespace db
