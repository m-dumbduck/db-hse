#include <gtest/gtest.h>

#include "db/wal/database.h"
#include "tests/utils/wal/log_record_marshaller.h"
#include "tests/utils/wal/process.h"
#include "tests/utils/wal/storage.h"

namespace db {

namespace {

void WriteInitialState(const std::string& data_file) {
  auto storage = test::MakePersistentStorage(data_file);
  storage->Put(Key{1}, Value{0});
  storage->Put(Key{2}, Value{0});
  storage->Put(Key{3}, Value{0});
}

void CrashDuringDatabaseFlush(const std::string& data_file, const std::string& wal_file) {
  const pid_t pid = test::StartChild([&] {
    auto storage = test::MakePersistentStorage(data_file, {.stop_before_write = 2});
    Database database(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());

    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Update(TransactionId{1}, Key{2}, Value{1});
    database.Commit(TransactionId{1});

    database.Begin(TransactionId{2});
    database.Update(TransactionId{2}, Key{3}, Value{1});
  });
  test::WaitUntilStopped(pid);
  test::KillAndWait(pid);
}

void ExpectRecoveredState(const std::string& data_file) {
  auto storage = test::MakePersistentStorage(data_file);
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
  EXPECT_EQ(storage->Get(Key{2}), Value{1});
  EXPECT_EQ(storage->Get(Key{3}), Value{0});
}

}  // namespace

TEST(WalRecoveryCrash, RecoversAfterPartialDatabaseCacheFlush) {
  test::TemporaryDirectory directory;
  const std::string data_file = directory.Path("data");
  const std::string wal_file = directory.Path("wal");
  WriteInitialState(data_file);
  CrashDuringDatabaseFlush(data_file, wal_file);

  const pid_t recovery = test::StartChild([&] {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
  });
  test::WaitUntilExited(recovery);

  ExpectRecoveredState(data_file);
}

TEST(WalRecoveryCrash, RestartsRecoveryAfterAnotherCrash) {
  test::TemporaryDirectory directory;
  const std::string data_file = directory.Path("data");
  const std::string wal_file = directory.Path("wal");
  WriteInitialState(data_file);
  CrashDuringDatabaseFlush(data_file, wal_file);

  const pid_t interrupted_recovery = test::StartChild([&] {
    auto storage = test::MakePersistentStorage(data_file, {.stop_before_write = 2});
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
  });
  test::WaitUntilStopped(interrupted_recovery);
  test::KillAndWait(interrupted_recovery);

  const pid_t final_recovery = test::StartChild([&] {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
  });
  test::WaitUntilExited(final_recovery);

  ExpectRecoveredState(data_file);
}

TEST(WalRecoveryCrash, RollsBackAbortInterruptedBeforeAbortRecord) {
  test::TemporaryDirectory directory;
  const std::string data_file = directory.Path("data");
  const std::string wal_file = directory.Path("wal");
  {
    auto storage = test::MakePersistentStorage(data_file);
    storage->Put(Key{1}, Value{10});
    storage->Put(Key{2}, Value{20});
  }

  // Write 1 flushes key 1 = 11, write 2 flushes the restored key 2, the process stops before restoring key 1.
  const pid_t pid = test::StartChild([&] {
    auto storage = test::MakePersistentStorage(data_file, {.stop_before_write = 3});
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{11});
    database.Update(TransactionId{1}, Key{2}, Value{21});
    database.Abort(TransactionId{1});
  });
  test::WaitUntilStopped(pid);
  test::KillAndWait(pid);

  const pid_t recovery = test::StartChild([&] {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
  });
  test::WaitUntilExited(recovery);

  auto storage = test::MakePersistentStorage(data_file);
  EXPECT_EQ(storage->Get(Key{1}), Value{10});
  EXPECT_EQ(storage->Get(Key{2}), Value{20});
}

}  // namespace db
