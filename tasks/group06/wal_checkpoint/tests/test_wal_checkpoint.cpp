#include <gtest/gtest.h>
#include <signal.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "db/wal/database.h"
#include "db/wal/stable_log.h"
#include "tests/utils/wal/log_record_marshaller.h"
#include "tests/utils/wal/process.h"
#include "tests/utils/wal/storage.h"

namespace db {
namespace {

std::vector<LogRecord> ReadRecords(const std::string& file) {
  return test::MakeLogRecordMarshaller()->Deserialize(StableLog(file).ReadAll());
}

template <typename Record>
bool HasRecord(const std::vector<LogRecord>& records) {
  return std::any_of(records.begin(), records.end(),
                     [](const LogRecord& record) { return std::holds_alternative<Record>(record); });
}

class StopBeforeSecondCheckpointEnd final : public ILogRecordMarshaller {
 public:
  std::vector<uint8_t> Serialize(const LogRecord& record) const override {
    if (std::holds_alternative<CheckpointRecord>(record) && ++end_count_ == 2) {
      ::raise(SIGSTOP);
    }
    return delegate_->Serialize(record);
  }

  std::vector<LogRecord> Deserialize(const std::vector<uint8_t>& bytes) const override {
    return delegate_->Deserialize(bytes);
  }

 private:
  std::shared_ptr<ILogRecordMarshaller> delegate_ = test::MakeLogRecordMarshaller();
  mutable size_t end_count_ = 0;
};

class CountWritesToKeyOne final : public IPersistentStorage {
 public:
  explicit CountWritesToKeyOne(std::shared_ptr<IPersistentStorage> storage) : storage_(std::move(storage)) {}

  std::optional<Value> Get(const Key& key) const override { return storage_->Get(key); }
  void Put(const Key& key, const Value& value) override {
    writes_to_key_one += (key == Key{1});
    storage_->Put(key, value);
  }
  void Delete(const Key& key) override {
    writes_to_key_one += (key == Key{1});
    storage_->Delete(key);
  }

  size_t writes_to_key_one = 0;

 private:
  std::shared_ptr<IPersistentStorage> storage_;
};

}  // namespace

TEST(WalCheckpoint, AssignsSequentialLsnToWalRecords) {
  test::TemporaryDirectory directory;
  const auto wal_file = directory.Path("wal");
  Database database(test::MakeDatabaseCache(2), test::MakePersistentStorage(directory.Path("data")), wal_file,
                    test::MakeLogRecordMarshaller());

  database.Begin(TransactionId{1});
  database.Update(TransactionId{1}, Key{1}, Value{10});
  database.Commit(TransactionId{1});
  database.Checkpoint();

  const auto records = ReadRecords(wal_file);
  ASSERT_EQ(records.size(), 5);
  for (size_t i = 0; i < records.size(); ++i) {
    EXPECT_EQ(std::visit([](const auto& record) { return record.lsn; }, records[i]), i);
  }
}

TEST(WalCheckpoint, SavesActiveTransactionsAndDirtyKeysWithoutFlushingCache) {
  test::TemporaryDirectory directory;
  const auto wal_file = directory.Path("wal");
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  Database database(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());

  database.Begin(TransactionId{1});
  database.Update(TransactionId{1}, Key{1}, Value{1});
  database.Checkpoint();

  EXPECT_EQ(storage->Get(Key{1}), Value{0});
  const auto records = ReadRecords(wal_file);
  ASSERT_EQ(records.size(), 4);
  const auto& end = std::get<CheckpointRecord>(records.back());
  EXPECT_EQ(end.begin_lsn, std::get<BeginCheckpointRecord>(records[2]).lsn);
  EXPECT_EQ(end.active_transactions.at(TransactionId{1}), 0);
  EXPECT_EQ(end.dirty_keys.at(Key{1}), 1);
}

TEST(WalCheckpoint, RedoesDirtyChangesFromBeforeCheckpoint) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    Database database(test::MakeDatabaseCache(3), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Commit(TransactionId{1});
    database.Checkpoint();
    database.Begin(TransactionId{2});
    database.Update(TransactionId{2}, Key{2}, Value{2});
    database.Commit(TransactionId{2});
  }

  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
  EXPECT_EQ(storage->Get(Key{2}), Value{2});
  EXPECT_FALSE(StableLog(wal_file).ReadAll().empty());
}

TEST(WalCheckpoint, UndoesActiveTransactionThatBeganBeforeCheckpoint) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Update(TransactionId{1}, Key{2}, Value{2});  // Flushes key 1 before the checkpoint.
    database.Checkpoint();
    database.Begin(TransactionId{2});
    database.Update(TransactionId{2}, Key{3}, Value{3});
    database.Commit(TransactionId{2});
  }

  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), std::nullopt);
  EXPECT_EQ(storage->Get(Key{2}), std::nullopt);
  EXPECT_EQ(storage->Get(Key{3}), Value{3});
  const auto records = ReadRecords(wal_file);
  ASSERT_FALSE(records.empty());
  EXPECT_TRUE(std::holds_alternative<AbortRecord>(records.back()));
}

TEST(WalCheckpoint, RedoSkipsRecordsBeforeOldestRecLsn) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Commit(TransactionId{1});
    database.Begin(TransactionId{2});
    database.Update(TransactionId{2}, Key{2}, Value{2});  // Flushes key 1; key 2 stays dirty.
    database.Commit(TransactionId{2});
    database.Checkpoint();
  }

  auto storage = std::make_shared<CountWritesToKeyOne>(test::MakePersistentStorage(data_file));
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->writes_to_key_one, 0u);
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
  EXPECT_EQ(storage->Get(Key{2}), Value{2});
}

TEST(WalCheckpoint, ReplaysNormalAbortCompensation) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    Database database(test::MakeDatabaseCache(2), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Checkpoint();
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Abort(TransactionId{1});
  }

  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), std::nullopt);
  const auto records = ReadRecords(wal_file);
  ASSERT_FALSE(records.empty());
  EXPECT_TRUE(std::holds_alternative<AbortRecord>(records.back()));
  EXPECT_TRUE(HasRecord<CompensationRecord>(records));
}

TEST(WalCheckpointCrash, IgnoresCheckpointInterruptedBeforeEnd) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  const pid_t child = test::StartChild([&] {
    Database database(test::MakeDatabaseCache(2), test::MakePersistentStorage(data_file), wal_file,
                      std::make_shared<StopBeforeSecondCheckpointEnd>());
    database.Checkpoint();
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Commit(TransactionId{1});
    database.Checkpoint();
  });
  test::WaitUntilStopped(child);
  test::KillAndWait(child);

  const auto before = ReadRecords(wal_file);
  ASSERT_FALSE(before.empty());
  ASSERT_TRUE(std::holds_alternative<BeginCheckpointRecord>(before.back()));
  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
}

TEST(WalCheckpointCrash, ReusesLoggedCompensationAfterInterruptedUndo) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    Database database(test::MakeDatabaseCache(2), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Checkpoint();
  }

  const pid_t interrupted = test::StartChild([&] {
    auto storage = test::MakePersistentStorage(data_file, {.stop_before_write = 1});
    Database database(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  });
  test::WaitUntilStopped(interrupted);
  const auto during_undo = ReadRecords(wal_file);
  test::KillAndWait(interrupted);
  ASSERT_TRUE(HasRecord<CompensationRecord>(during_undo));

  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), std::nullopt);
  const auto records = ReadRecords(wal_file);
  ASSERT_FALSE(records.empty());
  EXPECT_TRUE(std::holds_alternative<AbortRecord>(records.back()));
  size_t compensations = 0;
  for (const auto& record : records) {
    compensations += std::holds_alternative<CompensationRecord>(record);
  }
  EXPECT_EQ(compensations, 1);
}

TEST(WalCheckpoint, UndoesTransactionThatBeganAfterCheckpoint) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Checkpoint();
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Update(TransactionId{1}, Key{2}, Value{2});  // Flushes key 1 to storage.
  }

  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), std::nullopt);
  EXPECT_EQ(storage->Get(Key{2}), std::nullopt);
}

TEST(WalCheckpointCrash, UndoesRemainingChangesAfterPartialCompensation) {
  test::TemporaryDirectory directory;
  const auto data_file = directory.Path("data");
  const auto wal_file = directory.Path("wal");
  {
    auto storage = test::MakePersistentStorage(data_file);
    for (uint8_t key = 1; key <= 3; ++key) {
      storage->Put(Key{key}, Value{0});
    }
  }
  {
    Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(data_file), wal_file,
                      test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{1});
    database.Update(TransactionId{1}, Key{1}, Value{1});
    database.Update(TransactionId{1}, Key{2}, Value{2});  // Flushes key 1.
    database.Update(TransactionId{1}, Key{3}, Value{3});  // Flushes key 2.
    database.Checkpoint();
  }

  // Undo compensates keys 3 and 2, then stops on the first storage write; key 1 is still uncompensated.
  const pid_t interrupted = test::StartChild([&] {
    auto storage = test::MakePersistentStorage(data_file, {.stop_before_write = 1});
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
  });
  test::WaitUntilStopped(interrupted);
  test::KillAndWait(interrupted);

  auto storage = test::MakePersistentStorage(data_file);
  Database recovered(test::MakeDatabaseCache(3), storage, wal_file, test::MakeLogRecordMarshaller());
  for (uint8_t key = 1; key <= 3; ++key) {
    EXPECT_EQ(storage->Get(Key{key}), Value{0}) << "key " << int{key};
  }
}

}  // namespace db
