#include <gtest/gtest.h>

#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "db/common/conv.h"
#include "db/concurrency/mvcc/transactional_store.h"

namespace db::concurrency {
namespace {

using TextEntry = std::pair<std::string, std::string>;

TransactionalStore MakeSerializableStore(std::initializer_list<TextEntry> initial_data = {}) {
  std::map<Key, Value> data;
  for (const auto& [key, value] : initial_data) {
    data.emplace(FromStr(key), FromStr(value));
  }
  return TransactionalStore(std::move(data));
}

TEST(SerializableSnapshotIsolation, AllowsOneRwAntidependency) {
  auto store = MakeSerializableStore({{"x", "old"}});
  TransactionId reader = store.Begin();
  TransactionId writer = store.Begin();

  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("old")));
  store.Write(writer, FromStr("x"), FromStr("new"));

  EXPECT_EQ(store.Commit(writer), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(reader), CommitResult::kCommitted);
}

TEST(SerializableSnapshotIsolation, PreventsWriteSkew) {
  auto store = MakeSerializableStore({{"a", "1"}, {"b", "1"}});
  TransactionId first = store.Begin();
  TransactionId second = store.Begin();

  store.Read(first, FromStr("a"));
  store.Read(first, FromStr("b"));
  store.Read(second, FromStr("a"));
  store.Read(second, FromStr("b"));
  store.Write(first, FromStr("a"), FromStr("0"));
  store.Write(second, FromStr("b"), FromStr("0"));

  EXPECT_EQ(store.Commit(first), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(second), CommitResult::kSerializationFailure);
}

TEST(SerializableSnapshotIsolation, RejectsAThreeTransactionDangerousStructure) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId first = store.Begin();
  TransactionId pivot = store.Begin();
  TransactionId last = store.Begin();

  store.Read(first, FromStr("x"));
  store.Write(pivot, FromStr("x"), FromStr("x1"));  // first -> pivot
  store.Read(pivot, FromStr("y"));
  store.Write(last, FromStr("y"), FromStr("y1"));  // pivot -> last

  EXPECT_EQ(store.Commit(first), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(pivot), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(last), CommitResult::kSerializationFailure);
}

TEST(SerializableSnapshotIsolation, DetectsAThreeTransactionCycleWhenEndpointsDoNotOverlap) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId pivot = store.Begin();
  TransactionId first_writer = store.Begin();

  store.Read(pivot, FromStr("y"));
  store.Write(first_writer, FromStr("y"), FromStr("y1"));  // pivot -> first_writer
  ASSERT_EQ(store.Commit(first_writer), CommitResult::kCommitted);

  TransactionId late_reader = store.Begin();
  EXPECT_EQ(store.Read(late_reader, FromStr("y")), std::optional<Value>(FromStr("y1")));  // first_writer -> late_reader
  store.Read(late_reader, FromStr("x"));
  store.Write(pivot, FromStr("x"), FromStr("x1"));  // late_reader -> pivot

  EXPECT_EQ(store.Commit(pivot), CommitResult::kSerializationFailure);
  EXPECT_EQ(store.Commit(late_reader), CommitResult::kCommitted);
}

TEST(SerializableSnapshotIsolation, DetectsWriteBeforeRead) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId late_reader = store.Begin();
  TransactionId early_writer = store.Begin();

  store.Read(early_writer, FromStr("y"));
  store.Write(early_writer, FromStr("x"), FromStr("x1"));
  EXPECT_EQ(store.Read(late_reader, FromStr("x")), std::optional<Value>(FromStr("x0")));  // late_reader -> early_writer
  store.Write(late_reader, FromStr("y"), FromStr("y1"));                                  // early_writer -> late_reader

  EXPECT_EQ(store.Commit(late_reader), CommitResult::kSerializationFailure);
  EXPECT_EQ(store.Commit(early_writer), CommitResult::kCommitted);
}

TEST(SerializableSnapshotIsolation, RetainsReadsAfterReaderCommits) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId committed_reader = store.Begin();
  TransactionId active = store.Begin();

  store.Read(active, FromStr("y"));
  store.Read(committed_reader, FromStr("x"));
  store.Write(committed_reader, FromStr("y"), FromStr("y1"));  // active -> committed_reader
  ASSERT_EQ(store.Commit(committed_reader), CommitResult::kCommitted);

  store.Write(active, FromStr("x"), FromStr("x1"));  // committed_reader -> active
  EXPECT_EQ(store.Commit(active), CommitResult::kSerializationFailure);
}

TEST(SerializableSnapshotIsolation, IgnoresReadsFromNonConcurrentTransactions) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId old_reader = store.Begin();
  store.Read(old_reader, FromStr("x"));
  ASSERT_EQ(store.Commit(old_reader), CommitResult::kCommitted);

  TransactionId pivot_candidate = store.Begin();
  TransactionId writer = store.Begin();
  store.Read(pivot_candidate, FromStr("y"));
  store.Write(writer, FromStr("y"), FromStr("y1"));  // pivot_candidate -> writer
  store.Write(pivot_candidate, FromStr("x"), FromStr("x1"));

  EXPECT_EQ(store.Commit(writer), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(pivot_candidate), CommitResult::kCommitted);
}

TEST(SerializableSnapshotIsolation, AbortRemovesDependencies) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId aborted_reader = store.Begin();
  TransactionId pivot_candidate = store.Begin();

  store.Read(aborted_reader, FromStr("x"));
  store.Write(pivot_candidate, FromStr("x"), FromStr("x1"));  // aborted_reader -> pivot_candidate
  store.Abort(aborted_reader);

  TransactionId writer = store.Begin();
  store.Read(pivot_candidate, FromStr("y"));
  store.Write(writer, FromStr("y"), FromStr("y1"));  // pivot_candidate -> writer

  EXPECT_EQ(store.Commit(writer), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(pivot_candidate), CommitResult::kCommitted);
}

TEST(SerializableSnapshotIsolation, DoesNotCreateSelfDependencies) {
  auto store = MakeSerializableStore({{"x", "old"}});
  TransactionId transaction = store.Begin();

  store.Read(transaction, FromStr("x"));
  store.Write(transaction, FromStr("x"), FromStr("new"));
  EXPECT_EQ(store.Commit(transaction), CommitResult::kCommitted);
}

TEST(SerializableSnapshotIsolation, AbortedWriterDoesNotAffectLaterTransactions) {
  auto store = MakeSerializableStore({{"x", "x0"}, {"y", "y0"}});
  TransactionId reader = store.Begin();
  TransactionId aborted_writer = store.Begin();
  store.Write(aborted_writer, FromStr("x"), FromStr("x1"));
  store.Read(reader, FromStr("x"));  // reader -> aborted_writer
  store.Abort(aborted_writer);

  TransactionId writer = store.Begin();
  store.Read(reader, FromStr("y"));
  store.Write(writer, FromStr("y"), FromStr("y1"));  // reader -> writer, still only one live edge

  EXPECT_EQ(store.Commit(writer), CommitResult::kCommitted);
  EXPECT_EQ(store.Commit(reader), CommitResult::kCommitted);
}

}  // namespace
}  // namespace db::concurrency
