#include "db/wal/log_buffer.h"

#include "db/common/macro.h"

namespace db {

void LogBuffer::Append(LogRecord record) { THROW_NOT_IMPLEMENTED; }

void LogBuffer::Flush(StableLog& stable_log, const ILogRecordMarshaller& marshaller) { THROW_NOT_IMPLEMENTED; }

}  // namespace db
