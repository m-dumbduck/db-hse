#include <exception>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "db/common/conv.h"
#include "db/concurrency/2pl/transaction.h"
#include "db/coroutine/event.h"
#include "gtest/gtest.h"

namespace db::concurrency::two_pl {
namespace {

using coro::Task;

class TwoPhaseLocking : public ::testing::Test {
 protected:
  coro::Scheduler scheduler;
  AsyncLockManager locks{scheduler};
  MemoryStorage storage{scheduler, {{FromStr("x"), FromStr("old")}, {FromStr("y"), FromStr("old")}}};
};

TEST_F(TwoPhaseLocking, ReadsOwnWritesAndCommitsLongValues) {
  auto body = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    auto missing = co_await tx->Read(FromStr("missing"));
    EXPECT_EQ(missing, std::nullopt);
    auto initial = co_await tx->ReadForUpdate(FromStr("x"));
    EXPECT_EQ(initial, std::optional<Value>(FromStr("old")));
    co_await tx->Write(FromStr("x"), FromStr("first"));
    auto own = co_await tx->Read(FromStr("x"));
    EXPECT_EQ(own, std::optional<Value>(FromStr("first")));
    co_await tx->Write(FromStr("x"), Value(4096, 42));
    own = co_await tx->ReadForUpdate(FromStr("x"));
    EXPECT_EQ(own, std::optional<Value>(Value(4096, 42)));
    EXPECT_EQ(storage.Snapshot().at(FromStr("x")), Value(4096, 42));
    co_await tx->Commit();
  };
  scheduler.Spawn(body());
  scheduler.Run();
  EXPECT_EQ(storage.Snapshot().at(FromStr("x")), Value(4096, 42));
  EXPECT_EQ(locks.GetStatistics().requests, 2);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

class RecordingStorage : public MemoryStorage {
 public:
  using MemoryStorage::MemoryStorage;
  std::vector<std::pair<Key, std::optional<Value>>> writes;

  Task<void> Write(Key key, std::optional<Value> value) override {
    co_await MemoryStorage::Write(key, value);
    writes.emplace_back(std::move(key), std::move(value));
  }
};

TEST_F(TwoPhaseLocking, AbortRestoresEveryWriteInReverseOrder) {
  const std::map<Key, Value> initial = {{FromStr("x"), FromStr("old")}, {FromStr("y"), FromStr("old")}, {{}, {}}};
  RecordingStorage recorded(scheduler, initial);
  auto body = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, recorded);
    co_await tx->Write(FromStr("x"), FromStr("first"));
    co_await tx->Write(FromStr("y"), FromStr("second"));
    co_await tx->Write(FromStr("x"), FromStr("third"));
    co_await tx->Write(FromStr("new"), Value{});
    co_await tx->Write(Key{}, Value(4096, 42));
    EXPECT_EQ(recorded.Snapshot().at(FromStr("x")), FromStr("third"));
    EXPECT_TRUE(recorded.Snapshot().contains(FromStr("new")));
    recorded.writes.clear();
    co_await tx->Abort();
    co_await tx->Abort();
    auto empty = MakeTransaction(locks, recorded);
    co_await empty->Commit();
  };
  scheduler.Spawn(body());
  scheduler.Run();
  const std::vector<std::pair<Key, std::optional<Value>>> expected = {{Key{}, Value{}},
                                                                      {FromStr("new"), std::nullopt},
                                                                      {FromStr("x"), FromStr("first")},
                                                                      {FromStr("y"), FromStr("old")},
                                                                      {FromStr("x"), FromStr("old")}};
  EXPECT_EQ(recorded.writes, expected);
  EXPECT_EQ(recorded.Snapshot(), initial);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(TwoPhaseLocking, CommitDoesNotWriteStorageAgain) {
  RecordingStorage recorded(scheduler);
  auto body = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, recorded);
    co_await tx->Write(FromStr("new"), Value{});
    EXPECT_EQ(recorded.Snapshot().at(FromStr("new")), Value{});
    recorded.writes.clear();
    co_await tx->Commit();
  };
  scheduler.Spawn(body());
  scheduler.Run();
  EXPECT_TRUE(recorded.writes.empty());
  EXPECT_EQ(recorded.Snapshot().at(FromStr("new")), Value{});
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(TwoPhaseLocking, WaitingReaderSeesOnlyCommittedValueAndOtherKeyProgresses) {
  coro::Event commit(scheduler);
  bool reader_done = false;
  bool independent_done = false;
  auto writer = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Write(FromStr("x"), FromStr("new"));
    co_await commit.Wait();
    co_await tx->Commit();
  };
  auto reader = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    auto value = co_await tx->Read(FromStr("x"));
    EXPECT_EQ(value, std::optional<Value>(FromStr("new")));
    co_await tx->Commit();
    reader_done = true;
  };
  auto independent = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Write(FromStr("y"), FromStr("independent"));
    co_await tx->Commit();
    independent_done = true;
  };
  scheduler.Spawn(writer());
  scheduler.RunUntilIdle();
  EXPECT_EQ(storage.Snapshot().at(FromStr("x")), FromStr("new"));
  scheduler.Spawn(reader());
  scheduler.Spawn(independent());
  scheduler.RunUntilIdle();
  EXPECT_FALSE(reader_done);
  EXPECT_TRUE(independent_done);
  EXPECT_EQ(locks.WaitingCount(), 1);
  commit.Set();
  scheduler.Run();
  EXPECT_TRUE(reader_done);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(TwoPhaseLocking, SharedReadersAndWriterFairness) {
  coro::Event finish_readers(scheduler);
  std::vector<int> order;
  auto read = [&](int number, bool wait) -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Read(FromStr("x"));
    order.push_back(number);
    if (wait) {
      co_await finish_readers.Wait();
    }
    co_await tx->Commit();
  };
  auto write = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Write(FromStr("x"), FromStr("new"));
    order.push_back(3);
    co_await tx->Commit();
  };
  scheduler.Spawn(read(1, true));
  scheduler.RunUntilIdle();
  scheduler.Spawn(read(2, false));
  scheduler.RunUntilIdle();
  EXPECT_EQ(order, std::vector<int>({1, 2}));
  scheduler.Spawn(write());
  scheduler.RunUntilIdle();
  scheduler.Spawn(read(4, false));
  scheduler.RunUntilIdle();
  EXPECT_EQ(order, std::vector<int>({1, 2}));
  EXPECT_EQ(locks.WaitingCount(), 2);
  finish_readers.Set();
  scheduler.Run();
  EXPECT_EQ(order, std::vector<int>({1, 2, 3, 4}));
}

TEST_F(TwoPhaseLocking, DeadlockKeepsWritesAndLocksUntilCallerAborts) {
  coro::Event continue_first(scheduler);
  coro::Event continue_second(scheduler);
  coro::Event abort_second(scheduler);
  bool deadlock_seen = false;
  bool first_committed = false;
  bool second_aborted = false;
  auto first = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Write(FromStr("x"), FromStr("winner"));
    co_await continue_first.Wait();
    co_await tx->Write(FromStr("y"), FromStr("winner"));
    co_await tx->Commit();
    first_committed = true;
  };
  auto second = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Write(FromStr("y"), FromStr("loser"));
    co_await continue_second.Wait();
    try {
      co_await tx->Write(FromStr("x"), FromStr("loser"));
    } catch (const Deadlock&) {
      deadlock_seen = true;
    }
    co_await abort_second.Wait();
    co_await tx->Abort();
    second_aborted = true;
  };
  scheduler.Spawn(first());
  scheduler.Spawn(second());
  scheduler.RunUntilIdle();
  continue_first.Set();
  scheduler.RunUntilIdle();
  EXPECT_EQ(locks.WaitingCount(), 1);
  continue_second.Set();
  scheduler.RunUntilIdle();
  EXPECT_TRUE(deadlock_seen);
  EXPECT_FALSE(first_committed);
  EXPECT_FALSE(second_aborted);
  EXPECT_EQ(locks.ActiveCount(), 2);
  EXPECT_EQ(locks.WaitingCount(), 1);
  EXPECT_EQ(storage.Snapshot().at(FromStr("y")), FromStr("loser"));
  abort_second.Set();
  scheduler.Run();
  EXPECT_TRUE(first_committed);
  EXPECT_TRUE(second_aborted);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 1);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(storage.Snapshot().at(FromStr("x")), FromStr("winner"));
  EXPECT_EQ(storage.Snapshot().at(FromStr("y")), FromStr("winner"));
}

class GatedStorage : public MemoryStorage {
 public:
  GatedStorage(coro::Scheduler& scheduler, Key key, Value value)
      : MemoryStorage(scheduler, {{FromStr("x"), FromStr("old")}, {FromStr("y"), FromStr("old")}}),
        resume(scheduler),
        key_(std::move(key)),
        value_(std::move(value)) {}
  coro::Event resume;
  bool entered = false;

  Task<void> Write(Key key, std::optional<Value> value) override {
    if (key == key_ && value == value_) {
      entered = true;
      co_await resume.Wait();
    }
    co_await MemoryStorage::Write(std::move(key), std::move(value));
  }

 private:
  Key key_;
  Value value_;
};

TEST_F(TwoPhaseLocking, WriteKeepsEveryLockUntilStorageCompletes) {
  GatedStorage gated(scheduler, FromStr("y"), FromStr("new"));
  bool writer_done = false;
  int readers_done = 0;
  auto writer = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, gated);
    co_await tx->Write(FromStr("x"), FromStr("new"));
    co_await tx->Write(FromStr("y"), FromStr("new"));
    co_await tx->Commit();
    writer_done = true;
  };
  auto reader = [&](Key key) -> Task<void> {
    auto tx = MakeTransaction(locks, gated);
    auto value = co_await tx->Read(std::move(key));
    EXPECT_EQ(value, std::optional<Value>(FromStr("new")));
    co_await tx->Commit();
    ++readers_done;
  };
  scheduler.Spawn(writer());
  scheduler.RunUntilIdle();
  EXPECT_TRUE(gated.entered);
  EXPECT_EQ(gated.Snapshot().at(FromStr("x")), FromStr("new"));
  scheduler.Spawn(reader(FromStr("x")));
  scheduler.Spawn(reader(FromStr("y")));
  scheduler.RunUntilIdle();
  EXPECT_FALSE(writer_done);
  EXPECT_EQ(readers_done, 0);
  EXPECT_EQ(locks.WaitingCount(), 2);
  gated.resume.Set();
  scheduler.Run();
  EXPECT_TRUE(writer_done);
  EXPECT_EQ(readers_done, 2);
}

TEST_F(TwoPhaseLocking, AbortKeepsEveryLockUntilLastUndoCompletes) {
  GatedStorage gated(scheduler, FromStr("x"), FromStr("old"));
  bool aborted = false;
  int readers_done = 0;
  auto writer = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, gated);
    co_await tx->Write(FromStr("x"), FromStr("new"));
    co_await tx->Write(FromStr("y"), FromStr("new"));
    co_await tx->Abort();
    aborted = true;
  };
  auto reader = [&](Key key) -> Task<void> {
    auto tx = MakeTransaction(locks, gated);
    auto value = co_await tx->Read(std::move(key));
    EXPECT_EQ(value, std::optional<Value>(FromStr("old")));
    co_await tx->Commit();
    ++readers_done;
  };
  scheduler.Spawn(writer());
  scheduler.RunUntilIdle();
  EXPECT_TRUE(gated.entered);
  EXPECT_EQ(gated.Snapshot().at(FromStr("x")), FromStr("new"));
  EXPECT_EQ(gated.Snapshot().at(FromStr("y")), FromStr("old"));
  scheduler.Spawn(reader(FromStr("x")));
  scheduler.Spawn(reader(FromStr("y")));
  scheduler.RunUntilIdle();
  EXPECT_FALSE(aborted);
  EXPECT_EQ(readers_done, 0);
  EXPECT_EQ(locks.WaitingCount(), 2);
  gated.resume.Set();
  scheduler.Run();
  EXPECT_TRUE(aborted);
  EXPECT_EQ(readers_done, 2);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

class FailingStorage : public MemoryStorage {
 public:
  using MemoryStorage::MemoryStorage;
  Key fail_key = FromStr("y");
  Value fail_value = FromStr("fail");
  bool fail_after_write = false;
  bool fail_read = false;
  bool fail = true;

  Task<std::optional<Value>> Read(Key key) override {
    if (fail_read && key == fail_key) {
      throw std::runtime_error("storage read failure");
    }
    co_return co_await MemoryStorage::Read(std::move(key));
  }

  Task<void> Write(Key key, std::optional<Value> value) override {
    if (fail && key == fail_key && value == fail_value) {
      fail = false;
      if (fail_after_write) {
        co_await MemoryStorage::Write(std::move(key), std::move(value));
      }
      throw std::runtime_error("storage failure");
    }
    co_await MemoryStorage::Write(std::move(key), std::move(value));
  }
};

TEST_F(TwoPhaseLocking, FailedWriteKeepsChangesUntilCallerAborts) {
  for (bool fail_after_write : {false, true}) {
    const auto initial = storage.Snapshot();
    FailingStorage failing(scheduler, initial);
    failing.fail_after_write = fail_after_write;
    bool failed = false;
    auto writer = [&]() -> Task<void> {
      auto tx = MakeTransaction(locks, failing);
      co_await tx->Write(FromStr("x"), FromStr("discard"));
      co_await tx->Write(FromStr("created"), Value{});
      try {
        co_await tx->Write(FromStr("y"), FromStr("fail"));
      } catch (const std::runtime_error&) {
        failed = true;
      }
      EXPECT_EQ(failing.Snapshot().at(FromStr("x")), FromStr("discard"));
      EXPECT_TRUE(failing.Snapshot().contains(FromStr("created")));
      EXPECT_EQ(failing.Snapshot().at(FromStr("y")), FromStr(fail_after_write ? "fail" : "old"));
      EXPECT_EQ(locks.ActiveCount(), 1);
      co_await tx->Abort();
      EXPECT_EQ(failing.Snapshot(), initial);
      EXPECT_EQ(locks.ActiveCount(), 0);
    };
    scheduler.Spawn(writer());
    scheduler.Run();
    EXPECT_TRUE(failed);
  }
}

TEST_F(TwoPhaseLocking, FailedReadKeepsEarlierWritesUntilCallerAborts) {
  for (bool for_update : {false, true}) {
    const auto initial = storage.Snapshot();
    FailingStorage failing(scheduler, initial);
    failing.fail_read = true;
    bool failed = false;
    auto body = [&]() -> Task<void> {
      auto tx = MakeTransaction(locks, failing);
      co_await tx->Write(FromStr("x"), FromStr("discard"));
      try {
        if (for_update) {
          co_await tx->ReadForUpdate(FromStr("y"));
        } else {
          co_await tx->Read(FromStr("y"));
        }
      } catch (const std::runtime_error&) {
        failed = true;
      }
      EXPECT_EQ(failing.Snapshot().at(FromStr("x")), FromStr("discard"));
      EXPECT_EQ(locks.ActiveCount(), 1);
      co_await tx->Abort();
      EXPECT_EQ(failing.Snapshot(), initial);
      EXPECT_EQ(locks.ActiveCount(), 0);
    };
    scheduler.Spawn(body());
    scheduler.Run();
    EXPECT_TRUE(failed);
  }
}

TEST_F(TwoPhaseLocking, FailedAbortKeepsLocksAndCanBeRetried) {
  FailingStorage failing(scheduler, storage.Snapshot());
  failing.fail_key = FromStr("x");
  failing.fail_value = FromStr("old");
  auto tx = MakeTransaction(locks, failing);
  bool failed = false;
  int readers_done = 0;
  auto writer = [&]() -> Task<void> {
    co_await tx->Write(FromStr("x"), FromStr("new"));
    co_await tx->Write(FromStr("y"), FromStr("new"));
    try {
      co_await tx->Abort();
    } catch (const std::runtime_error&) {
      failed = true;
    }
  };
  auto reader = [&](Key key) -> Task<void> {
    auto read_tx = MakeTransaction(locks, failing);
    auto value = co_await read_tx->Read(std::move(key));
    EXPECT_EQ(value, std::optional<Value>(FromStr("old")));
    co_await read_tx->Commit();
    ++readers_done;
  };
  scheduler.Spawn(writer());
  scheduler.Run();
  EXPECT_TRUE(failed);
  EXPECT_EQ(locks.ActiveCount(), 1);
  EXPECT_EQ(failing.Snapshot().at(FromStr("x")), FromStr("new"));
  EXPECT_EQ(failing.Snapshot().at(FromStr("y")), FromStr("old"));
  scheduler.Spawn(reader(FromStr("x")));
  scheduler.Spawn(reader(FromStr("y")));
  scheduler.RunUntilIdle();
  EXPECT_EQ(readers_done, 0);
  EXPECT_EQ(locks.WaitingCount(), 2);
  scheduler.Spawn(tx->Abort());
  scheduler.Run();
  EXPECT_EQ(readers_done, 2);
  EXPECT_EQ(failing.Snapshot(), storage.Snapshot());
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(TwoPhaseLocking, ApplicationExceptionRollsBackBeforeWakingWaiter) {
  coro::Event fail(scheduler);
  bool reader_done = false;
  auto writer = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    co_await tx->Write(FromStr("x"), FromStr("discard"));
    std::exception_ptr error;
    try {
      co_await fail.Wait();
      throw std::runtime_error("application failure");
    } catch (...) {
      error = std::current_exception();
    }
    co_await tx->Abort();
    std::rethrow_exception(error);
  };
  auto reader = [&]() -> Task<void> {
    auto tx = MakeTransaction(locks, storage);
    auto value = co_await tx->Read(FromStr("x"));
    EXPECT_EQ(value, std::optional<Value>(FromStr("old")));
    co_await tx->Commit();
    reader_done = true;
  };
  scheduler.Spawn(writer());
  scheduler.RunUntilIdle();
  scheduler.Spawn(reader());
  scheduler.RunUntilIdle();
  EXPECT_FALSE(reader_done);
  fail.Set();
  EXPECT_THROW(scheduler.Run(), std::runtime_error);
  EXPECT_TRUE(reader_done);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

Task<void> TransferRepeatedly(AsyncLockManager& locks, MemoryStorage& storage, int from, int to, int& committed) {
  for (int iteration = 0; iteration < 20;) {
    auto tx = MakeTransaction(locks, storage);
    std::exception_ptr error;
    try {
      auto lhs = co_await tx->ReadForUpdate(FromStr(std::to_string(from)));
      auto rhs = co_await tx->ReadForUpdate(FromStr(std::to_string(to)));
      co_await tx->Write(FromStr(std::to_string(from)), FromStr(std::to_string(std::stoi(ToStr(lhs.value())) - 1)));
      co_await tx->Write(FromStr(std::to_string(to)), FromStr(std::to_string(std::stoi(ToStr(rhs.value())) + 1)));
      co_await tx->Commit();
      ++committed;
      ++iteration;
      continue;
    } catch (const Deadlock&) {
      // Retry with a new transaction and fresh reads after rollback.
    } catch (...) {
      error = std::current_exception();
    }
    co_await tx->Abort();
    if (error) {
      std::rethrow_exception(error);
    }
  }
}

TEST(TwoPhaseLockingCoroutines, TransfersPreserveBalances) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  std::map<Key, Value> initial;
  for (int account = 0; account < 8; ++account) {
    initial.emplace(FromStr(std::to_string(account)), FromStr("1000"));
  }
  MemoryStorage storage(scheduler, initial);
  int committed = 0;
  for (int account = 0; account < 8; ++account) {
    int next = (account + 1) % 8;
    scheduler.Spawn(TransferRepeatedly(locks, storage, account, next, committed));
    scheduler.Spawn(TransferRepeatedly(locks, storage, next, account, committed));
  }
  scheduler.Run();
  EXPECT_EQ(committed, 320);
  EXPECT_EQ(storage.Snapshot(), initial);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
}

}  // namespace
}  // namespace db::concurrency::two_pl
