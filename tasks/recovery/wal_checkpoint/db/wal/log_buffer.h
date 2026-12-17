#pragma once

#include <vector>

#include "db/wal/log_record_marshaller.h"
#include "db/wal/stable_log.h"
#include "db/wal/types.h"

namespace db {

class LogBuffer {
 public:
  void Append(LogRecord record);
  void Flush(StableLog& stable_log, const ILogRecordMarshaller& marshaller);

 private:
  std::vector<LogRecord> records_;
};

}  // namespace db
