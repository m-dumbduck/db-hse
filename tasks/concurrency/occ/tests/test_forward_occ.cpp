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

OccStore MakeForwardStore(std::initializer_list<TextEntry> initial_data = {}) {
  std::map<Key, Value> data;
  for (const auto& [key, value] : initial_data) {
    data.emplace(FromStr(key), FromStr(value));
  }
  return OccStore(ValidationMode::kForward, std::move(data));
}

TEST(ForwardOcc, AbortsWriterThatConflictsWithAnActiveReader) {
  auto store = MakeForwardStore({{"x", "old"}});
  TransactionId reader = store.Begin();
  EXPECT_EQ(store.Read(reader, FromStr("x")), std::optional<Value>(FromStr("old")));

  TransactionId writer = store.Begin();
  store.Write(writer, FromStr("x"), FromStr("new"));

  // R(T_reader) intersects W(T_writer), so forward validation aborts the writer.
  CommitResult result = store.Commit(writer);
  EXPECT_EQ(result.status, CommitStatus::kConflict);
  EXPECT_EQ(result.conflict, (Conflict{.transaction_id = reader, .key = FromStr("x")}));
  EXPECT_EQ(store.Commit(reader).status, CommitStatus::kCommitted);

  TransactionId observer = store.Begin();
  EXPECT_EQ(store.Read(observer, FromStr("x")), std::optional<Value>(FromStr("old")));
}

TEST(ForwardOcc, FinishedReadersStopBlockingWriters) {
  auto store = MakeForwardStore({{"x", "old"}});
  TransactionId first = store.Begin();
  TransactionId second = store.Begin();
  store.Read(first, FromStr("x"));
  store.Read(second, FromStr("x"));

  store.Abort(first);
  TransactionId blocked_writer = store.Begin();
  store.Write(blocked_writer, FromStr("x"), FromStr("new"));

  // T_first is gone, but T_second is still an active reader.
  EXPECT_EQ(store.Commit(blocked_writer).status, CommitStatus::kConflict);

  store.Abort(second);
  TransactionId retry = store.Begin();
  store.Write(retry, FromStr("x"), FromStr("new"));
  EXPECT_EQ(store.Commit(retry).status, CommitStatus::kCommitted);
}

TEST(ForwardOcc, AllowsBlindWritesToTheSameKey) {
  auto store = MakeForwardStore({{"x", "0"}});
  TransactionId first = store.Begin();
  TransactionId second = store.Begin();
  store.Write(first, FromStr("x"), FromStr("1"));
  store.Write(second, FromStr("x"), FromStr("2"));

  // Forward OCC checks W(T) against active read sets, not against other write sets.
  EXPECT_EQ(store.Commit(first).status, CommitStatus::kCommitted);
  EXPECT_EQ(store.Commit(second).status, CommitStatus::kCommitted);
}

TEST(ForwardOcc, RejectsCommitHistoryGarbageCollection) {
  auto store = MakeForwardStore();

  EXPECT_THROW(store.CollectGarbage(), GarbageCollectionNotSupported);
}

}  // namespace
}  // namespace db::concurrency::occ
