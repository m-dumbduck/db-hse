#include <gtest/gtest.h>

#include <vector>

#include "db/wal/database.h"
#include "db/wal/stable_log.h"
#include "tests/utils/wal/log_record_marshaller.h"
#include "tests/utils/wal/process.h"
#include "tests/utils/wal/storage.h"

namespace db {

TEST(WalDatabase, ExecutesTransaction) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{10});

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  database.Begin(TransactionId{1});
  EXPECT_EQ(database.Get(TransactionId{1}, Key{1}), Value{10});

  database.Update(TransactionId{1}, Key{1}, Value{11});
  EXPECT_EQ(database.Get(TransactionId{1}, Key{1}), Value{11});

  database.Delete(TransactionId{1}, Key{1});
  EXPECT_EQ(database.Get(TransactionId{1}, Key{1}), std::nullopt);
  database.Commit(TransactionId{1});
}

TEST(WalDatabase, FlushesFullCache) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{10});
  storage->Put(Key{2}, Value{20});

  Database database(test::MakeDatabaseCache(1), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  database.Begin(TransactionId{1});
  database.Update(TransactionId{1}, Key{1}, Value{11});
  database.Update(TransactionId{1}, Key{2}, Value{21});

  EXPECT_EQ(storage->Get(Key{1}), Value{11});
  EXPECT_EQ(database.Get(TransactionId{1}, Key{2}), Value{21});
  database.Commit(TransactionId{1});
}

TEST(WalDatabase, CommitMakesWalStable) {
  test::TemporaryDirectory directory;
  const std::string wal_file = directory.Path("wal");
  Database database(test::MakeDatabaseCache(1), test::MakePersistentStorage(directory.Path("data")), wal_file,
                    test::MakeLogRecordMarshaller());

  database.Begin(TransactionId{1});
  database.Update(TransactionId{1}, Key{1}, Value{10});
  database.Commit(TransactionId{1});

  const std::vector<LogRecord> records = test::MakeLogRecordMarshaller()->Deserialize(StableLog(wal_file).ReadAll());
  ASSERT_EQ(records.size(), 3);
  EXPECT_EQ(std::get<BeginRecord>(records[0]).tx_id, TransactionId{1});
  const auto& change = std::get<ChangeRecord>(records[1]);
  EXPECT_EQ(change.tx_id, TransactionId{1});
  EXPECT_EQ(change.key, Key{1});
  EXPECT_EQ(change.old_value, std::nullopt);
  EXPECT_EQ(change.new_value, Value{10});
  EXPECT_EQ(std::get<CommitRecord>(records[2]).tx_id, TransactionId{1});
}

TEST(WalDatabase, AbortRestoresChangesFlushedToStorage) {
  test::TemporaryDirectory directory;
  const std::string wal_file = directory.Path("wal");
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{10});
  storage->Put(Key{2}, Value{20});
  Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());

  database.Begin(TransactionId{1});
  database.Update(TransactionId{1}, Key{1}, Value{11});
  database.Delete(TransactionId{1}, Key{2});
  ASSERT_EQ(storage->Get(Key{1}), Value{11});
  database.Abort(TransactionId{1});

  EXPECT_EQ(storage->Get(Key{1}), Value{10});
  EXPECT_EQ(storage->Get(Key{2}), Value{20});
  const std::vector<LogRecord> records = test::MakeLogRecordMarshaller()->Deserialize(StableLog(wal_file).ReadAll());
  ASSERT_FALSE(records.empty());
  ASSERT_TRUE(std::holds_alternative<AbortRecord>(records.back()));
  EXPECT_EQ(std::get<AbortRecord>(records.back()).tx_id, TransactionId{1});
}

TEST(WalDatabase, SequentialTransactionsMayUseSameKey) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());

  database.Begin(TransactionId{1});
  database.Update(TransactionId{1}, Key{1}, Value{1});
  database.Commit(TransactionId{1});

  database.Begin(TransactionId{2});
  EXPECT_EQ(database.Get(TransactionId{2}, Key{1}), Value{1});
  database.Update(TransactionId{2}, Key{1}, Value{2});
  database.Commit(TransactionId{2});
}

TEST(WalDatabase, InterleavedTransactionsUseDisjointKeys) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());

  database.Begin(TransactionId{1});
  database.Begin(TransactionId{2});
  database.Update(TransactionId{1}, Key{1}, Value{10});
  database.Update(TransactionId{2}, Key{2}, Value{20});
  database.Commit(TransactionId{2});
  database.Commit(TransactionId{1});

  database.Begin(TransactionId{3});
  EXPECT_EQ(database.Get(TransactionId{3}, Key{1}), Value{10});
  EXPECT_EQ(database.Get(TransactionId{3}, Key{2}), Value{20});
  database.Commit(TransactionId{3});
}

}  // namespace db
