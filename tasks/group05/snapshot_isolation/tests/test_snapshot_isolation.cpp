#include <gtest/gtest.h>

#include <initializer_list>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "db/common/conv.h"
#include "db/concurrency/mvcc/transactional_store.h"

namespace db::concurrency {
namespace {

using TextEntry = std::pair<std::string, std::string>;

TransactionalStore MakeStore(std::initializer_list<TextEntry> initial_data = {}) {
  std::map<Key, Value> data;
  for (const auto& [key, value] : initial_data) {
    data.emplace(FromStr(key), FromStr(value));
  }
  return TransactionalStore(std::move(data));
}

TEST(SnapshotIsolation, ReadsInitialDataAndMissingKeys) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId transaction = store.Begin();

  EXPECT_EQ(store.Read(transaction, FromStr("x")), std::optional<Value>(FromStr("old")));
  EXPECT_EQ(store.Read(transaction, FromStr("missing")), std::nullopt);
  EXPECT_EQ(store.Commit(transaction), CommitResult::kCommitted);
}

TEST(SnapshotIsolation, KeepsAStableSnapshot) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId reader = store.Begin();
  TransactionId writer = store.Begin();

  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("old")));
  store.Write(writer, FromStr("x"), FromStr("new"));
  ASSERT_EQ(store.Commit(writer), CommitResult::kCommitted);
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("old")));
  EXPECT_EQ(store.Commit(reader), CommitResult::kCommitted);

  TransactionId later_reader = store.Begin();
  EXPECT_EQ(store.Read(later_reader, FromStr("x")), std::optional<Value>(FromStr("new")));
}

TEST(SnapshotIsolation, ReadsOwnWritesAndDeletes) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId transaction = store.Begin();

  store.Write(transaction, FromStr("x"), FromStr("first"));
  EXPECT_EQ(store.Read(transaction, FromStr("x")), std::optional<Value>(FromStr("first")));
  store.Write(transaction, FromStr("x"), FromStr("second"));
  EXPECT_EQ(store.Read(transaction, FromStr("x")), std::optional<Value>(FromStr("second")));
  store.Delete(transaction, FromStr("x"));
  EXPECT_EQ(store.Read(transaction, FromStr("x")), std::nullopt);
  store.Write(transaction, FromStr("x"), FromStr("restored"));
  EXPECT_EQ(store.Read(transaction, FromStr("x")), std::optional<Value>(FromStr("restored")));
}

TEST(SnapshotIsolation, AbortDoesNotPublishWrites) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId transaction = store.Begin();
  store.Write(transaction, FromStr("x"), FromStr("new"));
  store.Write(transaction, FromStr("y"), FromStr("created"));
  store.Abort(transaction);

  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("old")));
  EXPECT_EQ(store.Read(reader, FromStr("y")), std::nullopt);
}

TEST(SnapshotIsolation, FirstCommitterWinsWriteConflict) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId first = store.Begin();
  TransactionId second = store.Begin();

  store.Write(first, FromStr("x"), FromStr("first"));
  store.Write(second, FromStr("x"), FromStr("second"));
  EXPECT_EQ(store.Commit(first), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(second), CommitResult::kWriteConflict);

  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("first")));
}

TEST(SnapshotIsolation, ConflictMakesTheWholeCommitAtomic) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId winner = store.Begin();
  TransactionId loser = store.Begin();

  store.Write(winner, FromStr("x"), FromStr("winner"));
  store.Write(loser, FromStr("x"), FromStr("loser"));
  store.Write(loser, FromStr("y"), FromStr("must-not-appear"));
  ASSERT_EQ(store.Commit(winner), CommitResult::kCommitted);
  ASSERT_EQ(store.Commit(loser), CommitResult::kWriteConflict);

  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("winner")));
  EXPECT_EQ(store.Read(reader, FromStr("y")), std::nullopt);
}

TEST(SnapshotIsolation, DeleteCreatesAVisibleTombstone) {
  auto store = MakeStore({{"x", "old"}});
  TransactionId old_reader = store.Begin();
  TransactionId deleter = store.Begin();
  store.Delete(deleter, FromStr("x"));
  ASSERT_EQ(store.Commit(deleter), CommitResult::kCommitted);

  EXPECT_EQ(store.Read(old_reader, FromStr("x")), std::optional<Value>(FromStr("old")));
  TransactionId new_reader = store.Begin();
  EXPECT_EQ(store.Read(new_reader, FromStr("x")), std::nullopt);
}

TEST(SnapshotIsolation, RejectsOperationsOnFinishedAndUnknownTransactions) {
  auto store = MakeStore();
  TransactionId committed = store.Begin();
  ASSERT_EQ(store.Commit(committed), CommitResult::kCommitted);

  EXPECT_THROW(store.Read(committed, FromStr("x")), std::logic_error);
  EXPECT_THROW(store.Write(committed, FromStr("x"), FromStr("value")), std::logic_error);
  EXPECT_THROW(store.Abort(committed), std::logic_error);
  EXPECT_THROW(store.Read(999, FromStr("x")), std::logic_error);
}

}  // namespace
}  // namespace db::concurrency
