#include <cstdint>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "db/common/conv.h"
#include "db/concurrency/ollp/ollp.h"
#include "gtest/gtest.h"

namespace db::concurrency::ollp {
namespace {

using coro::Task;

int64_t ToInt(const std::optional<Value>& value) { return std::stoll(ToStr(value.value())); }
Value FromInt(int64_t value) { return FromStr(std::to_string(value)); }

class Ollp : public ::testing::Test {
 protected:
  Task<void> Spawned(Body body) { co_await executor.Run(std::move(body)); }
  void Spawn(Body body) { scheduler.Spawn(Spawned(std::move(body))); }

  // Moves `amount` from `from` to `to`; the keys are known in advance.
  static Body Transfer(std::string from, std::string to, int64_t amount) {
    return [from, to, amount](IContext& context) -> Task<void> {
      auto a = ToInt(co_await context.Read(FromStr(from)));
      auto b = ToInt(co_await context.Read(FromStr(to)));
      co_await context.Write(FromStr(from), FromInt(a - amount));
      co_await context.Write(FromStr(to), FromInt(b + amount));
    };
  }

  // Increments the row the index entry points to: the second key depends on the first read.
  static Body IncrementThroughIndex(std::string index) {
    return [index](IContext& context) -> Task<void> {
      auto row = ToStr((co_await context.Read(FromStr(index))).value());
      auto value = ToInt(co_await context.Read(FromStr(row)));
      co_await context.Write(FromStr(row), FromInt(value + 1));
    };
  }

  int64_t Get(const std::string& key) { return std::stoll(ToStr(storage.Snapshot().at(FromStr(key)))); }

  coro::Scheduler scheduler;
  AsyncLockManager locks{scheduler};
  two_pl::MemoryStorage storage{scheduler,
                                {{FromStr("a"), FromStr("100")},
                                 {FromStr("b"), FromStr("100")},
                                 {FromStr("index"), FromStr("row1")},
                                 {FromStr("row1"), FromStr("0")},
                                 {FromStr("row2"), FromStr("0")}}};
  Executor executor{locks, storage};
};

TEST_F(Ollp, ReadsOwnWritesAndReconnaissancePublishesNothing) {
  int runs = 0;
  Spawn([&](IContext& context) -> Task<void> {
    ++runs;
    co_await context.Write(FromStr("a"), FromStr("new"));
    auto own = co_await context.Read(FromStr("a"));
    EXPECT_EQ(own, std::optional<Value>(FromStr("new")));
    if (runs == 1) {
      // Reconnaissance holds no locks, so nobody may see its writes.
      EXPECT_EQ(storage.Snapshot().at(FromStr("a")), FromStr("100"));
    }
    co_await context.Write(FromStr("b"), std::nullopt);
    auto deleted = co_await context.Read(FromStr("b"));
    EXPECT_EQ(deleted, std::nullopt);
  });
  scheduler.Run();
  EXPECT_EQ(storage.Snapshot().at(FromStr("a")), FromStr("new"));
  EXPECT_FALSE(storage.Snapshot().contains(FromStr("b")));
  EXPECT_EQ(executor.GetStatistics().committed, 1);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(Ollp, OppositeTransfersNeverDeadlock) {
  // Locks taken in access order, as 2PL takes them, deadlock on these transfers.
  for (int i = 0; i < 20; ++i) {
    Spawn(i % 2 ? Transfer("a", "b", 1) : Transfer("b", "a", 2));
  }
  scheduler.Run();
  EXPECT_EQ(Get("a") + Get("b"), 200);
  EXPECT_EQ(Get("a"), 110);
  EXPECT_EQ(executor.GetStatistics().committed, 20);
  EXPECT_EQ(executor.GetStatistics().restarts, 0);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 0);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(Ollp, ReadersDoNotBlockEachOther) {
  for (int i = 0; i < 10; ++i) {
    Spawn([](IContext& context) -> Task<void> {
      co_await context.Read(FromStr("a"));
      co_await context.Read(FromStr("a"));
      co_await context.Read(FromStr("b"));
    });
  }
  scheduler.Run();
  EXPECT_EQ(executor.GetStatistics().committed, 10);
  EXPECT_EQ(locks.GetStatistics().waits, 0);
}

TEST_F(Ollp, CommittedRunsSeeOnlyConsistentState) {
  // The last run of a body is the committed one, so `seen` keeps what each auditor
  // observed under its locks; reconnaissance may see anything.
  std::vector<int64_t> seen(10);
  for (int i = 0; i < 30; ++i) {
    if (i % 3 == 0) {
      Spawn([&seen, i](IContext& context) -> Task<void> {
        auto a = ToInt(co_await context.Read(FromStr("a")));
        auto b = ToInt(co_await context.Read(FromStr("b")));
        seen[i / 3] = a + b;
      });
    } else {
      Spawn(i % 2 ? Transfer("a", "b", 7) : Transfer("b", "a", 4));
    }
  }
  scheduler.Run();
  EXPECT_EQ(seen, std::vector<int64_t>(10, 200));
  EXPECT_EQ(executor.GetStatistics().committed, 30);
}

TEST_F(Ollp, RestartsWhenThePointerMovesAfterReconnaissance) {
  int runs = 0;
  Spawn([&](IContext& context) -> Task<void> {
    ++runs;
    auto row = ToStr((co_await context.Read(FromStr("index"))).value());
    if (runs == 1) {
      // A writer outside this transaction moves the pointer right after reconnaissance read it.
      co_await storage.Write(FromStr("index"), FromStr("row2"));
    }
    auto value = ToInt(co_await context.Read(FromStr(row)));
    co_await context.Write(FromStr(row), FromInt(value + 1));
  });
  scheduler.Run();
  EXPECT_EQ(Get("row1"), 0);
  EXPECT_EQ(Get("row2"), 1);
  // One restart at least: how many depends on how the next prediction is made.
  EXPECT_GE(executor.GetStatistics().restarts, 1);
  EXPECT_EQ(executor.GetStatistics().committed, 1);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(Ollp, UnpredictedKeyIsNeverUsedWithoutItsLock) {
  // After the pointer moves, `row2` is outside the prediction. Touching it without its lock
  // races with the direct increments below and loses one of them.
  int runs = 0;
  Spawn([&](IContext& context) -> Task<void> {
    ++runs;
    auto row = ToStr((co_await context.Read(FromStr("index"))).value());
    if (runs == 1) {
      co_await storage.Write(FromStr("index"), FromStr("row2"));
    }
    auto value = ToInt(co_await context.Read(FromStr(row)));
    co_await context.Write(FromStr(row), FromInt(value + 1));
  });
  for (int i = 0; i < 20; ++i) {
    Spawn([](IContext& context) -> Task<void> {
      auto value = ToInt(co_await context.Read(FromStr("row2")));
      co_await context.Write(FromStr("row2"), FromInt(value + 1));
    });
  }
  scheduler.Run();
  EXPECT_EQ(Get("row1"), 0);
  EXPECT_EQ(Get("row2"), 21);
}

TEST_F(Ollp, RestartsWhenAPredictedReadBecomesAWrite) {
  int runs = 0;
  Spawn([&](IContext& context) -> Task<void> {
    ++runs;
    auto mode = ToStr((co_await context.Read(FromStr("index"))).value());
    co_await context.Read(FromStr("a"));
    if (runs == 1) {
      // Reconnaissance predicted only a read lock on `a`.
      co_await storage.Write(FromStr("index"), FromStr("write"));
    }
    if (mode == "write") {
      co_await context.Write(FromStr("a"), FromStr("written"));
    }
  });
  scheduler.Run();
  EXPECT_EQ(storage.Snapshot().at(FromStr("a")), FromStr("written"));
  EXPECT_GE(executor.GetStatistics().restarts, 1);
}

TEST_F(Ollp, BodyErrorDiscardsWritesAndReleasesLocks) {
  struct Insufficient : std::runtime_error {
    Insufficient() : std::runtime_error("insufficient funds") {}
  };
  bool thrown = false;
  auto caller = [&]() -> Task<void> {
    try {
      co_await executor.Run([](IContext& context) -> Task<void> {
        co_await context.Write(FromStr("a"), FromStr("0"));
        throw Insufficient();
      });
    } catch (const Insufficient&) {
      thrown = true;
    }
  };
  scheduler.Spawn(caller());
  scheduler.Run();
  EXPECT_TRUE(thrown);
  EXPECT_EQ(Get("a"), 100);
  EXPECT_EQ(executor.GetStatistics().committed, 0);
  EXPECT_EQ(locks.ActiveCount(), 0);
}

TEST_F(Ollp, ReconnaissanceErrorIsNotFinal) {
  // Reconnaissance sees a stale balance and the body throws; the locked run sees the
  // topped-up balance and commits.
  int runs = 0;
  Spawn([&](IContext& context) -> Task<void> {
    ++runs;
    auto balance = ToInt(co_await context.Read(FromStr("a")));
    if (runs == 1) {
      co_await storage.Write(FromStr("a"), FromStr("500"));
    }
    if (balance < 300) {
      throw std::runtime_error("insufficient funds");
    }
    co_await context.Write(FromStr("a"), FromInt(balance - 300));
  });
  scheduler.Run();
  EXPECT_EQ(Get("a"), 200);
  EXPECT_EQ(executor.GetStatistics().committed, 1);
}

TEST_F(Ollp, RandomDependentWorkloadIsSerializable) {
  std::mt19937 random(7);
  int increments = 0;
  int64_t a = 100;
  for (int i = 0; i < 100; ++i) {
    switch (random() % 3) {
      case 0:
        Spawn(IncrementThroughIndex("index"));
        ++increments;
        break;
      case 1: {
        auto target = random() % 2 ? "row1" : "row2";
        Spawn([target](IContext& context) -> Task<void> { co_await context.Write(FromStr("index"), FromStr(target)); });
        break;
      }
      default:
        if (random() % 2) {
          Spawn(Transfer("a", "b", 3));
          a -= 3;
        } else {
          Spawn(Transfer("b", "a", 5));
          a += 5;
        }
    }
  }
  scheduler.Run();
  EXPECT_EQ(Get("row1") + Get("row2"), increments);
  EXPECT_EQ(Get("a"), a);
  EXPECT_EQ(Get("b"), 200 - a);
  EXPECT_EQ(executor.GetStatistics().committed, 100);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 0);
  EXPECT_EQ(locks.ActiveCount(), 0);
  EXPECT_EQ(locks.WaitingCount(), 0);
}

TEST_F(Ollp, PointerChasingUnderContentionLosesNoIncrements) {
  int increments = 0;
  for (int i = 0; i < 120; ++i) {
    if (i % 4 == 0) {
      Spawn([i](IContext& context) -> Task<void> {
        co_await context.Write(FromStr("index"), FromStr(i % 8 ? "row1" : "row2"));
      });
    } else {
      Spawn(IncrementThroughIndex("index"));
      ++increments;
    }
  }
  scheduler.Run();
  EXPECT_EQ(Get("row1") + Get("row2"), increments);
  EXPECT_EQ(locks.GetStatistics().deadlocks, 0);
}

}  // namespace
}  // namespace db::concurrency::ollp
