#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "db/wal/database.h"
#include "db/wal/stable_log.h"
#include "tests/utils/wal/log_record_marshaller.h"
#include "tests/utils/wal/process.h"
#include "tests/utils/wal/storage.h"

namespace db {

TEST(WalWriteCrash, WalIsStableBeforeDatabaseCacheFlush) {
  test::TemporaryDirectory directory;
  const std::string data_file = directory.Path("data");
  const std::string wal_file = directory.Path("wal");
  {
    auto storage = test::MakePersistentStorage(data_file);
    storage->Put(Key{1}, Value{10});
    storage->Put(Key{2}, Value{20});
  }

  const pid_t pid = test::StartChild([&] {
    auto storage = test::MakePersistentStorage(data_file, {.stop_before_write = 1});
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{11});
    database.Update(TransactionId{1}, Key{2}, Value{21});
  });

  test::WaitUntilStopped(pid);
  const std::vector<LogRecord> records = test::MakeLogRecordMarshaller()->Deserialize(StableLog(wal_file).ReadAll());
  test::KillAndWait(pid);

  const auto flushed_change = std::find_if(records.begin(), records.end(), [](const LogRecord& record) {
    const auto* change = std::get_if<ChangeRecord>(&record);
    return change != nullptr && change->key == Key{1};
  });

  ASSERT_NE(flushed_change, records.end());
  EXPECT_EQ(std::get<ChangeRecord>(*flushed_change).old_value, Value{10});
  EXPECT_EQ(std::get<ChangeRecord>(*flushed_change).new_value, Value{11});
}

}  // namespace db
