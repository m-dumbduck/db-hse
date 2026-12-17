#include <set>
#include <utility>
#include <vector>

#include "db/common/conv.h"
#include "db/concurrency/2pl/async_lock_manager.h"
#include "gtest/gtest.h"

namespace db::concurrency::two_pl {
namespace {

using coro::Task;

TEST(AsyncLockManager, BeginProducesUniqueIdsAndCountsActiveTransactions) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
  std::set<TransactionId> ids;
  for (size_t i = 0; i < 32; ++i) {
    EXPECT_TRUE(ids.insert(locks.Begin()).second);
    EXPECT_EQ(locks.ActiveCount(), i + 1);
  }
  for (auto id : ids) {
    locks.End(id);
  }
  EXPECT_EQ(locks.ActiveCount(), 0);
  const auto next = locks.Begin();
  EXPECT_FALSE(ids.contains(next));
  locks.End(next);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.GetStatistics().requests, 0);
  EXPECT_EQ(locks.GetStatistics().waits, 0);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 0);
}

TEST(AsyncLockManager, AcquireIsLazyAndAcquiresUncontendedLock) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  const auto id = locks.Begin();
  auto acquire = locks.Acquire(id, Key{}, LockType::kWrite);
  EXPECT_EQ(locks.GetStatistics().requests, 0);
  scheduler.Spawn(std::move(acquire));
  EXPECT_EQ(locks.GetStatistics().requests, 0);
  scheduler.Run();
  EXPECT_EQ(locks.GetStatistics().requests, 1);
  EXPECT_EQ(locks.GetStatistics().waits, 0);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
  EXPECT_EQ(scheduler.PendingTasks(), 0);
  locks.End(id);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST(AsyncLockManager, SharedReadersBlockWriterAndLaterReaderKeepsFifoOrder) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  const auto first_reader = locks.Begin();
  const auto second_reader = locks.Begin();
  const auto writer = locks.Begin();
  const auto late_reader = locks.Begin();
  std::vector<int> order;
  auto acquire = [&](TransactionId id, LockType type, int number) -> Task<void> {
    co_await locks.Acquire(id, FromStr("x"), type);
    order.push_back(number);
  };
  scheduler.Spawn(acquire(first_reader, LockType::kRead, 1));
  scheduler.RunUntilIdle();
  scheduler.Spawn(acquire(second_reader, LockType::kRead, 2));
  scheduler.RunUntilIdle();
  EXPECT_EQ(order, (std::vector<int>{1, 2}));
  scheduler.Spawn(acquire(writer, LockType::kWrite, 3));
  scheduler.RunUntilIdle();
  EXPECT_EQ(locks.WaitingCount(), 1);
  scheduler.Spawn(acquire(late_reader, LockType::kRead, 4));
  scheduler.RunUntilIdle();
  EXPECT_EQ(order, (std::vector<int>{1, 2}));
  EXPECT_EQ(locks.WaitingCount(), 2);
  locks.End(first_reader);
  scheduler.RunUntilIdle();
  EXPECT_EQ(order, (std::vector<int>{1, 2}));
  EXPECT_EQ(locks.WaitingCount(), 2);
  locks.End(second_reader);
  EXPECT_EQ(order, (std::vector<int>{1, 2}));
  scheduler.RunUntilIdle();
  EXPECT_EQ(order, (std::vector<int>{1, 2, 3}));
  EXPECT_EQ(locks.WaitingCount(), 1);
  locks.End(writer);
  scheduler.Run();
  EXPECT_EQ(order, (std::vector<int>{1, 2, 3, 4}));
  locks.End(late_reader);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
  EXPECT_EQ(locks.GetStatistics().requests, 4);
  EXPECT_EQ(locks.GetStatistics().waits, 2);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 0);
  EXPECT_EQ(scheduler.PendingTasks(), 0);
}

TEST(AsyncLockManager, EndReleasesAllKeysAndWakesTheirWaiters) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  const auto owner = locks.Begin();
  auto hold = [&]() -> Task<void> {
    co_await locks.Acquire(owner, FromStr("x"), LockType::kWrite);
    co_await locks.Acquire(owner, FromStr("y"), LockType::kWrite);
  };
  scheduler.Spawn(hold());
  scheduler.Run();
  int acquired = 0;
  auto wait = [&](Key key) -> Task<void> {
    const auto id = locks.Begin();
    co_await locks.Acquire(id, std::move(key), LockType::kWrite);
    ++acquired;
    locks.End(id);
  };
  scheduler.Spawn(wait(FromStr("x")));
  scheduler.Spawn(wait(FromStr("y")));
  scheduler.RunUntilIdle();
  EXPECT_EQ(acquired, 0);
  EXPECT_EQ(locks.WaitingCount(), 2);
  locks.End(owner);
  scheduler.Run();
  EXPECT_EQ(acquired, 2);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
  EXPECT_EQ(locks.GetStatistics().requests, 4);
  EXPECT_EQ(locks.GetStatistics().waits, 2);
  EXPECT_EQ(scheduler.PendingTasks(), 0);
}

TEST(AsyncLockManager, DeadlockPreservesLocksUntilExplicitEnd) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  const auto first = locks.Begin();
  const auto second = locks.Begin();
  scheduler.Spawn(locks.Acquire(first, FromStr("x"), LockType::kWrite));
  scheduler.Spawn(locks.Acquire(second, FromStr("y"), LockType::kWrite));
  scheduler.Run();
  bool first_acquired = false;
  auto wait = [&]() -> Task<void> {
    co_await locks.Acquire(first, FromStr("y"), LockType::kWrite);
    first_acquired = true;
  };
  scheduler.Spawn(wait());
  scheduler.RunUntilIdle();
  bool deadlock = false;
  auto conflict = [&]() -> Task<void> {
    try {
      co_await locks.Acquire(second, FromStr("x"), LockType::kWrite);
    } catch (const Deadlock&) {
      deadlock = true;
    }
  };
  scheduler.Spawn(conflict());
  scheduler.RunUntilIdle();
  EXPECT_TRUE(deadlock);
  EXPECT_FALSE(first_acquired);
  EXPECT_EQ(locks.ActiveCount(), 2);
  EXPECT_EQ(locks.WaitingCount(), 1);
  EXPECT_EQ(locks.GetStatistics().requests, 4);
  EXPECT_EQ(locks.GetStatistics().waits, 1);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 1);

  const auto reader = locks.Begin();
  bool reader_acquired = false;
  auto read = [&]() -> Task<void> {
    co_await locks.Acquire(reader, FromStr("y"), LockType::kRead);
    reader_acquired = true;
  };
  scheduler.Spawn(read());
  scheduler.RunUntilIdle();
  EXPECT_FALSE(reader_acquired);
  EXPECT_EQ(locks.WaitingCount(), 2);
  locks.End(second);
  scheduler.RunUntilIdle();
  EXPECT_TRUE(first_acquired);
  EXPECT_FALSE(reader_acquired);
  EXPECT_EQ(locks.WaitingCount(), 1);
  locks.End(first);
  scheduler.Run();
  EXPECT_TRUE(reader_acquired);
  locks.End(reader);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
  EXPECT_EQ(locks.GetStatistics().requests, 5);
  EXPECT_EQ(locks.GetStatistics().waits, 2);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 1);
  EXPECT_EQ(scheduler.PendingTasks(), 0);
}

TEST(AsyncLockManager, EndWakesOnlyGrantedReaders) {
  coro::Scheduler scheduler;
  AsyncLockManager locks(scheduler);
  const auto writer_x = locks.Begin();
  const auto writer_y = locks.Begin();
  scheduler.Spawn(locks.Acquire(writer_x, FromStr("x"), LockType::kWrite));
  scheduler.Spawn(locks.Acquire(writer_y, FromStr("y"), LockType::kWrite));
  scheduler.Run();

  int readers_x = 0;
  int readers_y = 0;
  auto read = [&](Key key, int& completed) -> Task<void> {
    const auto id = locks.Begin();
    co_await locks.Acquire(id, std::move(key), LockType::kRead);
    ++completed;
    locks.End(id);
  };
  scheduler.Spawn(read(FromStr("x"), readers_x));
  scheduler.Spawn(read(FromStr("x"), readers_x));
  scheduler.Spawn(read(FromStr("y"), readers_y));
  scheduler.RunUntilIdle();
  EXPECT_EQ(locks.WaitingCount(), 3);
  locks.End(writer_x);
  EXPECT_EQ(locks.WaitingCount(), 1);
  EXPECT_EQ(readers_x, 0);
  scheduler.RunUntilIdle();
  EXPECT_EQ(readers_x, 2);
  EXPECT_EQ(readers_y, 0);
  locks.End(writer_y);
  scheduler.Run();
  EXPECT_EQ(readers_y, 1);
  EXPECT_EQ(locks.WaitingCount(), 0);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(scheduler.PendingTasks(), 0);
}

}  // namespace
}  // namespace db::concurrency::two_pl
