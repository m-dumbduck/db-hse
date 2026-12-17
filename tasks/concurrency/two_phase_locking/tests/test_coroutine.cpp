#include <memory>
#include <stdexcept>
#include <vector>

#include "db/coroutine/event.h"
#include "db/coroutine/scheduler.h"
#include "gtest/gtest.h"

namespace db::coro {
namespace {

Task<std::unique_ptr<int>> NestedValue(Scheduler& scheduler, int depth) {
  if (depth == 0) {
    co_await scheduler.Yield();
    co_return std::make_unique<int>(42);
  }
  co_return co_await NestedValue(scheduler, depth - 1);
}

TEST(Coroutine, LazyTasksYieldAndReturnMoveOnlyValues) {
  Scheduler scheduler;
  std::vector<int> order;
  auto first = [&]() -> Task<void> {
    order.push_back(1);
    auto value = co_await NestedValue(scheduler, 100);
    EXPECT_EQ(*value, 42);
    order.push_back(3);
  };
  auto second = [&]() -> Task<void> {
    order.push_back(2);
    co_return;
  };
  scheduler.Spawn(first());
  scheduler.Spawn(second());
  EXPECT_TRUE(order.empty());
  ASSERT_TRUE(scheduler.RunOne());
  EXPECT_EQ(order, std::vector<int>({1}));
  scheduler.Run();
  EXPECT_EQ(order, std::vector<int>({1, 2, 3}));
  EXPECT_EQ(scheduler.PendingTasks(), 0);
}

TEST(Coroutine, EventSupportsSignalBeforeAndAfterWait) {
  Scheduler scheduler;
  Event before(scheduler);
  Event after(scheduler);
  bool done = false;
  before.Set();
  auto work = [&]() -> Task<void> {
    co_await before.Wait();
    co_await after.Wait();
    done = true;
  };
  scheduler.Spawn(work());
  scheduler.RunUntilIdle();
  EXPECT_FALSE(done);
  EXPECT_EQ(scheduler.PendingTasks(), 1);
  after.Set();
  after.Set();
  EXPECT_FALSE(done);
  scheduler.Run();
  EXPECT_TRUE(done);
}

Task<void> ThrowNested(Scheduler& scheduler) {
  co_await scheduler.Yield();
  throw std::runtime_error("nested failure");
}

TEST(Coroutine, ExceptionUnwindsFramesAndOtherRootsFinish) {
  Scheduler scheduler;
  auto value = std::make_shared<int>(1);
  bool other_done = false;
  auto failure = [&]() -> Task<void> {
    auto owned = value;
    co_await ThrowNested(scheduler);
  };
  auto other = [&]() -> Task<void> {
    co_await scheduler.Yield();
    other_done = true;
  };
  scheduler.Spawn(failure());
  scheduler.Spawn(other());
  EXPECT_THROW(scheduler.Run(), std::runtime_error);
  EXPECT_TRUE(other_done);
  EXPECT_EQ(value.use_count(), 1);
  EXPECT_EQ(scheduler.PendingTasks(), 0);
}

TEST(Coroutine, SignalDoesNotLoseWakeupsOrResumeTwice) {
  Scheduler scheduler;
  int completed = 0;
  std::vector<std::unique_ptr<Event>> events;
  auto wait = [&](Event& event) -> Task<void> {
    co_await event.Wait();
    ++completed;
  };
  auto signal = [&](Event& event) -> Task<void> {
    co_await scheduler.Yield();
    event.Set();
    event.Set();
  };
  for (int i = 0; i < 500; ++i) {
    auto& event = *events.emplace_back(std::make_unique<Event>(scheduler));
    scheduler.Spawn(wait(event));
    scheduler.Spawn(signal(event));
  }
  scheduler.Run();
  EXPECT_EQ(completed, 500);
}

}  // namespace
}  // namespace db::coro
