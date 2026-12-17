#include <gtest/gtest.h>

#include <optional>
#include <vector>

#include "db/wal/database.h"
#include "db/wal/stable_log.h"
#include "tests/utils/wal/log_record_marshaller.h"
#include "tests/utils/wal/process.h"
#include "tests/utils/wal/storage.h"

namespace db {

namespace {

void WriteWal(const std::string& wal_file, const std::vector<LogRecord>& records) {
  const auto marshaller = test::MakeLogRecordMarshaller();
  StableLog log(wal_file);
  for (const LogRecord& record : records) {
    log.Append(marshaller->Serialize(record));
  }
}

}  // namespace

TEST(WalRecovery, RedoesCommittedChange) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{0},
                                          .new_value = Value{1},
                                      },
                                      CommitRecord{.lsn = 0, .tx_id = {1}},
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
}

TEST(WalRecovery, UndoesUncommittedChange) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{1});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{0},
                                          .new_value = Value{1},
                                      },
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{0});
}

TEST(WalRecovery, UndoesChangesInReverseOrder) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{2});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{0},
                                          .new_value = Value{1},
                                      },
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{1},
                                          .new_value = Value{2},
                                      },
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{0});
}

TEST(WalRecovery, RedoesCommittedDelete) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{1});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{1},
                                          .new_value = std::nullopt,
                                      },
                                      CommitRecord{.lsn = 0, .tx_id = {1}},
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), std::nullopt);
}

TEST(WalRecovery, RedoesCommittedInsert) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = std::nullopt,
                                          .new_value = Value{1},
                                      },
                                      CommitRecord{.lsn = 0, .tx_id = {1}},
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
}

TEST(WalRecovery, UndoesUncommittedDelete) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{1},
                                          .new_value = std::nullopt,
                                      },
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
}

TEST(WalRecovery, ReplaysSequentialTransactionsOnSameKey) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{0},
                                          .new_value = Value{1},
                                      },
                                      CommitRecord{.lsn = 0, .tx_id = {1}},
                                      BeginRecord{.lsn = 0, .tx_id = {2}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {2},
                                          .key = {1},
                                          .old_value = Value{1},
                                          .new_value = Value{2},
                                      },
                                      CommitRecord{.lsn = 0, .tx_id = {2}},
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{2});
}

TEST(WalRecovery, IgnoresIncompleteWalTail) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  const std::string wal_file = directory.Path("wal");
  WriteWal(wal_file, {
                         BeginRecord{.lsn = 0, .tx_id = {1}},
                         ChangeRecord{
                             .lsn = 0,
                             .tx_id = {1},
                             .key = {1},
                             .old_value = Value{0},
                             .new_value = Value{1},
                         },
                         CommitRecord{.lsn = 0, .tx_id = {1}},
                     });

  const auto marshaller = test::MakeLogRecordMarshaller();
  std::vector<uint8_t> incomplete = marshaller->Serialize(BeginRecord{.lsn = 0, .tx_id = {2}});
  incomplete.pop_back();
  {
    StableLog log(wal_file);
    log.Append(incomplete);
  }

  Database database(test::MakeDatabaseCache(2), storage, wal_file, test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
}

TEST(WalRecovery, CanRunMoreThanOnce) {
  test::TemporaryDirectory directory;
  const std::string data_file = directory.Path("data");
  const std::string wal_file = directory.Path("wal");
  auto storage = test::MakePersistentStorage(data_file);
  storage->Put(Key{1}, Value{0});
  WriteWal(wal_file, {
                         BeginRecord{.lsn = 0, .tx_id = {1}},
                         ChangeRecord{
                             .lsn = 0,
                             .tx_id = {1},
                             .key = {1},
                             .old_value = Value{0},
                             .new_value = Value{1},
                         },
                         CommitRecord{.lsn = 0, .tx_id = {1}},
                     });

  {
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
  }
  {
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
  }
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
}

TEST(WalRecovery, TruncatesWalAfterSuccessfulRecovery) {
  test::TemporaryDirectory directory;
  const std::string wal_file = directory.Path("wal");
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  WriteWal(wal_file, {
                         BeginRecord{.lsn = 0, .tx_id = {1}},
                         ChangeRecord{
                             .lsn = 0,
                             .tx_id = {1},
                             .key = {1},
                             .old_value = Value{0},
                             .new_value = Value{1},
                         },
                         CommitRecord{.lsn = 0, .tx_id = {1}},
                     });

  Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());

  EXPECT_EQ(storage->Get(Key{1}), Value{1});
  EXPECT_TRUE(StableLog(wal_file).ReadAll().empty());
}

TEST(WalRecovery, RetiresUndoneTransactions) {
  test::TemporaryDirectory directory;
  const std::string data_file = directory.Path("data");
  const std::string wal_file = directory.Path("wal");
  auto storage = test::MakePersistentStorage(data_file);
  storage->Put(Key{1}, Value{0});
  storage->Put(Key{1}, Value{1});
  WriteWal(wal_file, {
                         BeginRecord{.lsn = 0, .tx_id = {1}},
                         ChangeRecord{
                             .lsn = 0,
                             .tx_id = {1},
                             .key = {1},
                             .old_value = Value{0},
                             .new_value = Value{1},
                         },
                     });

  {
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
  }
  EXPECT_EQ(storage->Get(Key{1}), Value{0});
  {
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
    database.Begin(TransactionId{2});
    database.Update(TransactionId{2}, Key{1}, Value{2});
    database.Commit(TransactionId{2});
  }
  {
    Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());
  }

  EXPECT_EQ(storage->Get(Key{1}), Value{2});
}

TEST(WalRecovery, DoesNotUndoCompletedAbortOverLaterCommit) {
  test::TemporaryDirectory directory;
  const std::string wal_file = directory.Path("wal");
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  WriteWal(wal_file, {
                         BeginRecord{.lsn = 0, .tx_id = {1}},
                         ChangeRecord{
                             .lsn = 0,
                             .tx_id = {1},
                             .key = {1},
                             .old_value = Value{0},
                             .new_value = Value{1},
                         },
                         AbortRecord{.lsn = 0, .tx_id = {1}},
                         BeginRecord{.lsn = 0, .tx_id = {2}},
                         ChangeRecord{
                             .lsn = 0,
                             .tx_id = {2},
                             .key = {1},
                             .old_value = Value{0},
                             .new_value = Value{2},
                         },
                         CommitRecord{.lsn = 0, .tx_id = {2}},
                     });

  Database database(test::MakeDatabaseCache(1), storage, wal_file, test::MakeLogRecordMarshaller());

  EXPECT_EQ(storage->Get(Key{1}), Value{2});
}

TEST(WalRecovery, DoesNotRedoAbortedTransaction) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{0});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{0},
                                          .new_value = Value{1},
                                      },
                                      AbortRecord{.lsn = 0, .tx_id = {1}},
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{0});
}

TEST(WalRecovery, UndoesUncommittedInsert) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{1});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = std::nullopt,
                                          .new_value = Value{1},
                                      },
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), std::nullopt);
}

TEST(WalRecovery, DistinguishesReusedTransactionIds) {
  test::TemporaryDirectory directory;
  auto storage = test::MakePersistentStorage(directory.Path("data"));
  storage->Put(Key{1}, Value{1});
  storage->Put(Key{2}, Value{2});
  WriteWal(directory.Path("wal"), {
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {1},
                                          .old_value = Value{0},
                                          .new_value = Value{1},
                                      },
                                      CommitRecord{.lsn = 0, .tx_id = {1}},
                                      BeginRecord{.lsn = 0, .tx_id = {1}},
                                      ChangeRecord{
                                          .lsn = 0,
                                          .tx_id = {1},
                                          .key = {2},
                                          .old_value = Value{0},
                                          .new_value = Value{2},
                                      },
                                  });

  Database database(test::MakeDatabaseCache(2), storage, directory.Path("wal"), test::MakeLogRecordMarshaller());
  EXPECT_EQ(storage->Get(Key{1}), Value{1});
  EXPECT_EQ(storage->Get(Key{2}), Value{0});
}

}  // namespace db
