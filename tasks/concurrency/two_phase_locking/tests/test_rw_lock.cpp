#include <algorithm>
#include <iterator>
#include <random>
#include <set>
#include <variant>

#include "db/concurrency/lock/rw_lock.h"
#include "gtest/gtest.h"

namespace db::concurrency {
namespace {

TEST(RWLock, InitialState) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{}));
}

TEST(RWLock, WriteLockSimple) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  RWLock::TransactionId id1{1};
  EXPECT_TRUE(lock->RequestLock(id1, RWLock::Type::kWrite));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kWrite}}));

  lock->ReleaseLock(id1);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{}));
}

TEST(RWLock, WriteLockIsExclusive) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  RWLock::TransactionId id1{uint64_t{1} << 63};
  EXPECT_TRUE(lock->RequestLock(id1, RWLock::Type::kWrite));

  RWLock::TransactionId id2{0};
  EXPECT_FALSE(lock->RequestLock(id2, RWLock::Type::kWrite));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kWrite}}));

  lock->ReleaseLock(id1);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id2, RWLock::Type::kWrite}}));

  lock->ReleaseLock(id2);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{}));
}

TEST(RWLock, ReadLockSimple) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  RWLock::TransactionId id1{1};
  EXPECT_TRUE(lock->RequestLock(id1, RWLock::Type::kRead));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kRead}}));

  lock->ReleaseLock(id1);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{}));
}

TEST(RWLock, ReadLockIsShared) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  RWLock::TransactionId id1{1};
  EXPECT_TRUE(lock->RequestLock(id1, RWLock::Type::kRead));

  RWLock::TransactionId id2{2};
  EXPECT_TRUE(lock->RequestLock(id2, RWLock::Type::kRead));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kRead}, {id2, RWLock::Type::kRead}}));

  lock->ReleaseLock(id1);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id2, RWLock::Type::kRead}}));

  lock->ReleaseLock(id2);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{}));
}

TEST(RWLock, ReadLocksAfterWriteLock) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  RWLock::TransactionId id1{1};
  EXPECT_TRUE(lock->RequestLock(id1, RWLock::Type::kWrite));

  RWLock::TransactionId id2{2};
  EXPECT_FALSE(lock->RequestLock(id2, RWLock::Type::kRead));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kWrite}}));

  RWLock::TransactionId id3{3};
  EXPECT_FALSE(lock->RequestLock(id3, RWLock::Type::kRead));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kWrite}}));

  lock->ReleaseLock(id1);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id2, RWLock::Type::kRead}, {id3, RWLock::Type::kRead}}));

  lock->ReleaseLock(id3);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id2, RWLock::Type::kRead}}));

  lock->ReleaseLock(id2);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{}));
}

TEST(RWLock, WriteLockAfterReadLock) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  RWLock::TransactionId id1{1};
  EXPECT_TRUE(lock->RequestLock(id1, RWLock::Type::kRead));

  RWLock::TransactionId id2{2};
  EXPECT_TRUE(lock->RequestLock(id2, RWLock::Type::kRead));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kRead}, {id2, RWLock::Type::kRead}}));

  RWLock::TransactionId id3{3};
  EXPECT_FALSE(lock->RequestLock(id3, RWLock::Type::kWrite));
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id1, RWLock::Type::kRead}, {id2, RWLock::Type::kRead}}));

  lock->ReleaseLock(id1);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id2, RWLock::Type::kRead}}));

  lock->ReleaseLock(id2);
  EXPECT_EQ(lock->CurrentHolders(), (RWLock::Holders{{id3, RWLock::Type::kWrite}}));
}

TEST(RWLock, ReleaseReportsOnlyNewOwnersInFifoOrder) {
  RWLock lock;
  EXPECT_TRUE(lock.Empty());
  ASSERT_TRUE(lock.RequestLock(9, RWLock::Type::kWrite));
  ASSERT_FALSE(lock.RequestLock(7, RWLock::Type::kRead));
  ASSERT_FALSE(lock.RequestLock(2, RWLock::Type::kRead));
  ASSERT_FALSE(lock.RequestLock(5, RWLock::Type::kWrite));
  ASSERT_FALSE(lock.RequestLock(1, RWLock::Type::kRead));

  EXPECT_EQ(lock.ReleaseLock(9), (std::vector<RWLock::TransactionId>{7, 2}));
  EXPECT_EQ(lock.CurrentHolders(), (RWLock::Holders{{2, RWLock::Type::kRead}, {7, RWLock::Type::kRead}}));
  EXPECT_FALSE(lock.Empty());
  EXPECT_TRUE(lock.ReleaseLock(7).empty());
  EXPECT_EQ(lock.ReleaseLock(2), (std::vector<RWLock::TransactionId>{5}));
  EXPECT_EQ(lock.ReleaseLock(5), (std::vector<RWLock::TransactionId>{1}));
  EXPECT_TRUE(lock.ReleaseLock(1).empty());
  EXPECT_TRUE(lock.Empty());
}

TEST(RWLock, NoStarvation) {
  std::shared_ptr<RWLock> lock = MakeRWLock();

  std::mt19937 rnd(2101);

  std::set<RWLock::TransactionId> requested_locks;
  std::set<RWLock::TransactionId> released_locks;

  constexpr uint16_t kOperations = 1000;
  for (uint16_t i = 0; i < kOperations; ++i) {
    uint32_t random_value = rnd() % 5;
    if (random_value == 0) {
      // release lock
      auto holders = lock->CurrentHolders();
      if (holders.empty()) {
        continue;
      } else if (holders.size() == 1 && holders[0].second == RWLock::Type::kWrite) {
        RWLock::TransactionId transaction_id = holders[0].first;
        ASSERT_TRUE(requested_locks.contains(transaction_id)) << "op = " << i << ", tx = " << transaction_id;

        lock->ReleaseLock(transaction_id);

        released_locks.insert(transaction_id);
      } else {
        RWLock::TransactionId transaction_id_to_release = holders[rnd() % holders.size()].first;
        ASSERT_TRUE(requested_locks.contains(transaction_id_to_release))
            << "op = " << i << ", tx = " << transaction_id_to_release;
        lock->ReleaseLock(transaction_id_to_release);

        released_locks.insert(transaction_id_to_release);
      }
    } else if (random_value == 1) {
#if 0
      std::cerr << "Request write lock for tx " << i << std::endl;
#endif
      RWLock::TransactionId id = i;
      // acquire write lock
      lock->RequestLock(id, RWLock::Type::kWrite);
      requested_locks.insert(id);
    } else {
#if 0
      std::cerr << "Request read lock for tx " << i << std::endl;
#endif
      RWLock::TransactionId id = i;
      // acquire read lock
      lock->RequestLock(id, RWLock::Type::kRead);
      requested_locks.insert(id);
    }
  }

  ASSERT_FALSE(requested_locks.empty());
  ASSERT_FALSE(released_locks.empty());

  ASSERT_TRUE(
      std::includes(requested_locks.begin(), requested_locks.end(), released_locks.begin(), released_locks.end()));

  std::vector<RWLock::TransactionId> non_processed_locks;
  std::set_difference(requested_locks.begin(), requested_locks.end(), released_locks.begin(), released_locks.end(),
                      std::back_inserter(non_processed_locks));

  if (!non_processed_locks.empty()) {
    RWLock::TransactionId first_non_released_lock = non_processed_locks[0];

    EXPECT_GT(first_non_released_lock, kOperations / 10);
  }
}

}  // namespace
}  // namespace db::concurrency
