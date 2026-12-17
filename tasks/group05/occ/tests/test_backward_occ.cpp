#include <gtest/gtest.h>

#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "db/common/conv.h"
#include "db/concurrency/occ/occ_store.h"

namespace db::concurrency::occ {
namespace {

using TextEntry = std::pair<std::string, std::string>;

OccStore MakeBackwardStore(std::initializer_list<TextEntry> initial_data = {}) {
  std::map<Key, Value> data;
  for (const auto& [key, value] : initial_data) {
    data.emplace(FromStr(key), FromStr(value));
  }
  return OccStore(ValidationMode::kBackward, std::move(data));
}

void WriteAndCommit(OccStore& store, const std::string& key, const std::string& value) {
  TransactionId transaction = store.Begin();
  store.Write(transaction, FromStr(key), FromStr(value));
  ASSERT_EQ(store.Commit(transaction).status, CommitStatus::kCommitted);
}

TEST(BackwardOcc, BuffersWritesAndDiscardsThemOnAbort) {
  auto store = MakeBackwardStore({{"x", "old"}});
  TransactionId transaction = store.Begin();

  store.Write(transaction, FromStr("x"), FromStr("new"));
  store.Write(transaction, FromStr("y"), FromStr("created"));
  EXPECT_EQ(store.Read(transaction, FromStr("x")), std::optional<Value>(FromStr("new")));
  store.Abort(transaction);

  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("old")));
  EXPECT_EQ(store.Read(reader, FromStr("y")), std::nullopt);
}

TEST(BackwardOcc, AbortsTransactionThatReadAStaleValue) {
  auto store = MakeBackwardStore({{"x", "0"}});
  TransactionId first = store.Begin();
  EXPECT_EQ(store.Read(first, FromStr("x")), std::optional<Value>(FromStr("0")));
  store.Write(first, FromStr("y"), FromStr("must-not-appear"));

  TransactionId second = store.Begin();
  store.Write(second, FromStr("x"), FromStr("1"));
  ASSERT_EQ(store.Commit(second).status, CommitStatus::kCommitted);

  // T_2 commits after T_1 starts and R(T_1) intersects W(T_2), so T_1 aborts.
  CommitResult result = store.Commit(first);
  EXPECT_EQ(result.status, CommitStatus::kConflict);
  EXPECT_EQ(result.conflict, (Conflict{.transaction_id = second, .key = FromStr("x")}));

  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("1")));
  EXPECT_EQ(store.Read(reader, FromStr("y")), std::nullopt);
}

TEST(BackwardOcc, AllowsBlindWritesToTheSameKey) {
  auto store = MakeBackwardStore({{"x", "0"}});
  TransactionId first = store.Begin();
  TransactionId second = store.Begin();
  store.Write(first, FromStr("x"), FromStr("1"));
  store.Write(second, FromStr("x"), FromStr("2"));

  // Neither transaction read x, so they can be ordered by their commits: T_1 < T_2.
  EXPECT_EQ(store.Commit(first).status, CommitStatus::kCommitted);
  EXPECT_EQ(store.Commit(second).status, CommitStatus::kCommitted);

  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("2")));
}

TEST(BackwardOcc, CollectsHistoryBeforeTheOldestActiveTransaction) {
  auto store = MakeBackwardStore();
  TransactionId old = store.Begin();
  WriteAndCommit(store, "a", "1");

  TransactionId young = store.Begin();
  WriteAndCommit(store, "b", "2");
  WriteAndCommit(store, "c", "3");

  // T_old may still need all three commit records.
  EXPECT_EQ(store.CollectGarbage(), 0U);

  store.Abort(old);
  // Only commit(a) happened before T_young started.
  EXPECT_EQ(store.CollectGarbage(), 1U);
  EXPECT_EQ(store.CollectGarbage(), 0U);

  store.Abort(young);
  EXPECT_EQ(store.CollectGarbage(), 2U);
}

}  // namespace
}  // namespace db::concurrency::occ
