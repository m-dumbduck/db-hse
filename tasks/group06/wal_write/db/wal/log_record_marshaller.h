#pragma once

#include <vector>

#include "db/wal/types.h"

namespace db {

class ILogRecordMarshaller {
 public:
  virtual ~ILogRecordMarshaller() = default;

  virtual std::vector<uint8_t> Serialize(const LogRecord& record) const = 0;

  // An incomplete record at the end is ignored.
  virtual std::vector<LogRecord> Deserialize(const std::vector<uint8_t>& data) const = 0;
};

}  // namespace db
