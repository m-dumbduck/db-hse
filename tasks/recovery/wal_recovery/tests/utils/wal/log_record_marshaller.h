#pragma once

#include <memory>

#include "db/wal/log_record_marshaller.h"

namespace db::test {

std::shared_ptr<ILogRecordMarshaller> MakeLogRecordMarshaller();

}  // namespace db::test
