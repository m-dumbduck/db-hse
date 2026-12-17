#include <algorithm>
#include <random>
#include <set>

#include "db/concurrency/lock/lock_manager.h"
#include "db/concurrency/lock/rw_lock.h"
#include "gtest/gtest.h"

namespace db::concurrency {
namespace {

TEST(LockManager, InitialState) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  EXPECT_EQ(lock_manager->CurrentState(), LockManager::State({}));
}

TEST(LockManager, OneTransaction) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  LockManager::ElementId element_id{1};

  LockManager::TransactionId tx_id{101};
  lock_manager->StartTransaction(tx_id);

  EXPECT_EQ(lock_manager->RequestLock(element_id, tx_id, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->CurrentState(), (LockManager::State({{element_id, {{tx_id, RWLock::Type::kWrite}}}})));

  lock_manager->EndTransaction(tx_id);
  EXPECT_EQ(lock_manager->CurrentState(), (LockManager::State({})));
}

TEST(LockManager, TwoTransactions) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  LockManager::ElementId element_id_1{1};
  LockManager::ElementId element_id_2{2};

  LockManager::TransactionId tx_id_1{101};
  LockManager::TransactionId tx_id_2{102};
  lock_manager->StartTransaction(tx_id_1);
  lock_manager->StartTransaction(tx_id_2);

  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kWait);

  lock_manager->EndTransaction(tx_id_1);

  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kAcquired);

  lock_manager->EndTransaction(tx_id_2);
}

TEST(LockManager, EndReportsNewOwners) {
  LockManager manager;
  using Type = LockManager::Type;
  using Response = LockManager::Response;
  for (uint8_t id = 1; id <= 7; ++id) {
    manager.StartTransaction(id);
  }
  ASSERT_EQ(manager.RequestLock({10}, 1, Type::kWrite), Response::kAcquired);
  ASSERT_EQ(manager.RequestLock({20}, 1, Type::kWrite), Response::kAcquired);
  ASSERT_EQ(manager.RequestLock({30}, 5, Type::kWrite), Response::kAcquired);
  ASSERT_EQ(manager.RequestLock({10}, 3, Type::kRead), Response::kWait);
  ASSERT_EQ(manager.RequestLock({10}, 2, Type::kRead), Response::kWait);
  ASSERT_EQ(manager.RequestLock({10}, 7, Type::kWrite), Response::kWait);
  ASSERT_EQ(manager.RequestLock({20}, 4, Type::kWrite), Response::kWait);
  ASSERT_EQ(manager.RequestLock({30}, 6, Type::kWrite), Response::kWait);

  auto granted = manager.EndTransaction(1);
  std::sort(granted.begin(), granted.end());
  EXPECT_EQ(granted, (std::vector<LockManager::TransactionId>{2, 3, 4}));
  EXPECT_EQ(manager.CurrentWaiters({30}), (LockManager::Waiters{{6, Type::kWrite}}));
  EXPECT_TRUE(manager.EndTransaction(3).empty());
  EXPECT_EQ(manager.EndTransaction(2), (std::vector<LockManager::TransactionId>{7}));
  EXPECT_TRUE(manager.EndTransaction(7).empty());
  EXPECT_TRUE(manager.EndTransaction(4).empty());
  EXPECT_EQ(manager.EndTransaction(5), (std::vector<LockManager::TransactionId>{6}));
  EXPECT_TRUE(manager.EndTransaction(6).empty());
  EXPECT_TRUE(manager.CurrentState().empty());
}

TEST(LockManager, Deadlock) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  LockManager::ElementId element_id_1{1};
  LockManager::ElementId element_id_2{2};

  LockManager::TransactionId tx_id_1{101};
  LockManager::TransactionId tx_id_2{102};
  lock_manager->StartTransaction(tx_id_1);
  lock_manager->StartTransaction(tx_id_2);

  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kWait);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAborted);

  lock_manager->EndTransaction(tx_id_1);
  lock_manager->EndTransaction(tx_id_2);
}

TEST(LockManager, DeadlockAfterRelease) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  LockManager::ElementId element_id_1{1};
  LockManager::ElementId element_id_2{2};

  LockManager::TransactionId tx_id_1{101};
  LockManager::TransactionId tx_id_2{102};
  LockManager::TransactionId tx_id_3{102};

  lock_manager->StartTransaction(tx_id_3);
  lock_manager->StartTransaction(tx_id_1);
  lock_manager->StartTransaction(tx_id_2);

  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kWait);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAborted);

  lock_manager->EndTransaction(tx_id_1);
  lock_manager->EndTransaction(tx_id_2);
}

TEST(LockManager, ThreeTransactionsDeadlock) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  LockManager::ElementId element_id_1{1};
  LockManager::ElementId element_id_2{2};
  LockManager::ElementId element_id_3{3};

  LockManager::TransactionId tx_id_1{101};
  LockManager::TransactionId tx_id_2{102};
  LockManager::TransactionId tx_id_3{103};

  lock_manager->StartTransaction(tx_id_1);
  lock_manager->StartTransaction(tx_id_2);
  lock_manager->StartTransaction(tx_id_3);

  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kAcquired);
  EXPECT_EQ(lock_manager->RequestLock(element_id_3, tx_id_3, RWLock::Type::kWrite), LockManager::Response::kAcquired);

  EXPECT_EQ(lock_manager->RequestLock(element_id_2, tx_id_1, RWLock::Type::kWrite), LockManager::Response::kWait);
  EXPECT_EQ(lock_manager->RequestLock(element_id_3, tx_id_2, RWLock::Type::kWrite), LockManager::Response::kWait);

  EXPECT_EQ(lock_manager->RequestLock(element_id_1, tx_id_3, RWLock::Type::kWrite), LockManager::Response::kAborted);

  lock_manager->EndTransaction(tx_id_3);
  lock_manager->EndTransaction(tx_id_2);
  lock_manager->EndTransaction(tx_id_1);
}

void CheckInvariants(const std::shared_ptr<LockManager>& lock_manager,
                     const std::vector<LockManager::ElementId>& elements) {
  auto state = lock_manager->CurrentState();

  // Invariant 1 & 2: Lock compatibility
  // - If write lock exists, it must be the only lock
  // - If no write lock, all locks must be read locks
  for (const auto& [elem_id, holders] : state) {
    bool has_write = false;
    for (const auto& [tx_id, type] : holders) {
      if (type == RWLock::Type::kWrite) {
        has_write = true;
        break;
      }
    }

    if (has_write) {
      EXPECT_EQ(holders.size(), 1) << "Write lock must be exclusive";
    } else {
      for (const auto& [tx_id, type] : holders) {
        EXPECT_EQ(type, RWLock::Type::kRead) << "Without write lock, all locks must be read locks";
      }
    }
  }

  // Invariant 3: No duplicate holders
  // Same transaction should not hold multiple locks on the same element
  for (const auto& [elem_id, holders] : state) {
    std::set<LockManager::TransactionId> tx_ids;
    for (const auto& [tx_id, type] : holders) {
      EXPECT_TRUE(tx_ids.insert(tx_id).second) << "Transaction holds duplicate lock on same element";
    }
  }
}

TEST(LockManager, GoodOrder) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  constexpr uint8_t kElementsCount = 10;
  std::vector<LockManager::ElementId> elements;
  for (uint8_t i = 0; i < kElementsCount; ++i) {
    elements.emplace_back(LockManager::ElementId{i});
  }

  constexpr uint32_t kOperations = 10'000;
  std::mt19937 rnd(2101);

  struct Transaction {
    LockManager::TransactionId id;
    std::vector<LockManager::ElementId> held_locks;
    bool is_waiting = false;
  };

  LockManager::TransactionId total_transactions = 0;
  std::deque<Transaction> active_tx;

  auto update_state = [&]() {
    for (auto& tx : active_tx) {
      for (size_t i = 0; i < tx.held_locks.size(); ++i) {
        auto current_holders = lock_manager->CurrentHolders(tx.held_locks[i]);
        auto current_waiters = lock_manager->CurrentWaiters(tx.held_locks[i]);

        bool in_current_holders = std::find_if(current_holders.begin(), current_holders.end(), [&](const auto& holder) {
                                    return holder.first == tx.id;
                                  }) != current_holders.end();
        bool in_current_waiters = std::find_if(current_waiters.begin(), current_waiters.end(), [&](const auto& waiter) {
                                    return waiter.first == tx.id;
                                  }) != current_waiters.end();

        bool is_last = i + 1 == tx.held_locks.size();
        if (!is_last) {
          ASSERT_TRUE(in_current_holders)
              << "Transaction " << debug::ToString(tx.id) << " holds lock "
              << ::testing::PrintToString(tx.held_locks[i]) << " but it is not in the current holders";
        } else {
          ASSERT_TRUE((in_current_waiters && tx.is_waiting) || in_current_holders)
              << "Transaction " << debug::ToString(tx.id) << " holds lock "
              << ::testing::PrintToString(tx.held_locks[i]) << " but it is not in the current waiters";
          if (in_current_holders) {
            tx.is_waiting = false;
          }
        }
      }
    }
  };

  for (uint32_t i = 0; i < kOperations; ++i) {
    update_state();
    CheckInvariants(lock_manager, elements);
    uint32_t random_value = rnd() % 5;

    if (random_value == 0) {
      LockManager::TransactionId new_tx = total_transactions++;

      lock_manager->StartTransaction(new_tx);
      active_tx.push_back(Transaction{new_tx, {}, false});

    } else if (random_value == 1) {
      std::vector<size_t> candidates;
      for (size_t j = 0; j < active_tx.size(); ++j) {
        if (!active_tx[j].is_waiting) {
          candidates.push_back(j);
        }
      }

      if (candidates.empty()) {
        ASSERT_TRUE(active_tx.empty()) << "Deadlock happened, but not found, operation: " << i;
        continue;
      }

      size_t idx = candidates[rnd() % candidates.size()];
      lock_manager->EndTransaction(active_tx[idx].id);
      active_tx.erase(active_tx.begin() + idx);
    } else {
      bool is_write = (rnd() % 4 == 0);

      std::vector<size_t> candidates;
      for (size_t j = 0; j < active_tx.size(); ++j) {
        if (!active_tx[j].is_waiting) {
          candidates.push_back(j);
        }
      }

      if (candidates.empty()) {
        ASSERT_TRUE(active_tx.empty()) << "Deadlock happened, but not found, operation: " << i;
        continue;
      }

      size_t idx = candidates[rnd() % candidates.size()];
      auto& tx = active_tx[idx];

      uint8_t min_element_id = 0;
      if (!tx.held_locks.empty()) {
        min_element_id = tx.held_locks.back()[0] + 1;
      }

      std::vector<LockManager::ElementId> available_elements;
      for (uint8_t elem_idx = min_element_id; elem_idx < kElementsCount; ++elem_idx) {
        available_elements.push_back(elements[elem_idx]);
      }

      if (!available_elements.empty()) {
        LockManager::ElementId target_elem = available_elements[rnd() % available_elements.size()];
        RWLock::Type lock_type = is_write ? RWLock::Type::kWrite : RWLock::Type::kRead;

        auto response = lock_manager->RequestLock(target_elem, tx.id, lock_type);

        if (response == LockManager::Response::kAcquired) {
          tx.held_locks.push_back(target_elem);
        } else if (response == LockManager::Response::kWait) {
          tx.held_locks.push_back(target_elem);
          tx.is_waiting = true;
        } else if (response == LockManager::Response::kAborted) {
          ASSERT_TRUE(false) << "Deadlock detected with good ordering, operation: " << i;
        }
      }
    }
  }

  while (!active_tx.empty()) {
    update_state();
    bool erased_something = false;
    for (size_t i = active_tx.size(); i >= 1; --i) {
      if (!active_tx[i - 1].is_waiting) {
        lock_manager->EndTransaction(active_tx[i - 1].id);
        active_tx.erase(active_tx.begin() + i - 1);
        erased_something = true;
        break;
      }
    }

    if (!erased_something) {
      ASSERT_TRUE(erased_something) << "Deadlock happened";
    }
  }
}

TEST(LockManager, RandomActions) {
  std::shared_ptr<LockManager> lock_manager = MakeLockManager();

  constexpr uint8_t kElementsCount = 10;
  std::vector<LockManager::ElementId> elements;
  for (uint8_t i = 0; i < kElementsCount; ++i) {
    elements.emplace_back(LockManager::ElementId{i});
  }

  constexpr uint32_t kOperations = 10'000;
  std::mt19937 rnd(2101);

  struct Transaction {
    LockManager::TransactionId id;
    std::vector<LockManager::ElementId> held_locks;
    bool is_waiting = false;
  };

  LockManager::TransactionId total_transactions = 0;
  std::deque<Transaction> active_tx;

  auto update_state = [&]() {
    for (auto& tx : active_tx) {
      for (size_t i = 0; i < tx.held_locks.size(); ++i) {
        auto current_holders = lock_manager->CurrentHolders(tx.held_locks[i]);
        auto current_waiters = lock_manager->CurrentWaiters(tx.held_locks[i]);

        bool in_current_holders = std::find_if(current_holders.begin(), current_holders.end(), [&](const auto& holder) {
                                    return holder.first == tx.id;
                                  }) != current_holders.end();
        bool in_current_waiters = std::find_if(current_waiters.begin(), current_waiters.end(), [&](const auto& waiter) {
                                    return waiter.first == tx.id;
                                  }) != current_waiters.end();

        bool is_last = i + 1 == tx.held_locks.size();
        if (!is_last) {
          ASSERT_TRUE(in_current_holders)
              << "Transaction " << debug::ToString(tx.id) << " holds lock "
              << ::testing::PrintToString(tx.held_locks[i]) << " but it is not in the current holders";
        } else {
          ASSERT_TRUE((in_current_waiters && tx.is_waiting) || in_current_holders)
              << "Transaction " << debug::ToString(tx.id) << " holds lock "
              << ::testing::PrintToString(tx.held_locks[i]) << " but it is not in the current waiters";
          if (in_current_holders) {
            tx.is_waiting = false;
          }
        }
      }
    }
  };

  for (uint32_t i = 0; i < kOperations; ++i) {
    update_state();
    CheckInvariants(lock_manager, elements);
    uint32_t random_value = rnd() % 5;

    if (random_value == 0) {
      LockManager::TransactionId new_tx = total_transactions++;

      lock_manager->StartTransaction(new_tx);
      active_tx.push_back(Transaction{new_tx, {}, false});

    } else if (random_value == 1) {
      std::vector<size_t> candidates;
      for (size_t j = 0; j < active_tx.size(); ++j) {
        if (!active_tx[j].is_waiting) {
          candidates.push_back(j);
        }
      }

      if (candidates.empty()) {
        ASSERT_TRUE(active_tx.empty()) << "Deadlock happened, but not found, operation: " << i;
        continue;
      }

      size_t idx = candidates[rnd() % candidates.size()];

#if 0
      std::cerr << "End transaction, operation: " << i << ", tx_id: " << debug::ToString(active_tx[idx].id)
                << std::endl;
#endif
      lock_manager->EndTransaction(active_tx[idx].id);
      active_tx.erase(active_tx.begin() + idx);

    } else {
      bool is_write = (rnd() % 4 == 0);

      std::vector<size_t> candidates;
      for (size_t j = 0; j < active_tx.size(); ++j) {
        if (!active_tx[j].is_waiting) {
          candidates.push_back(j);
        }
      }

      if (candidates.empty()) {
        ASSERT_TRUE(active_tx.empty()) << "Deadlock happened, but not found, operation: " << i << ", state:\n"
                                       << debug::ToString(*lock_manager);
        continue;
      }

      size_t idx = candidates[rnd() % candidates.size()];
      auto& tx = active_tx[idx];

      std::vector<LockManager::ElementId> available_elements;
      for (const auto& elem : elements) {
        if (std::find(tx.held_locks.begin(), tx.held_locks.end(), elem) == tx.held_locks.end()) {
          available_elements.push_back(elem);
        }
      }

      if (!available_elements.empty()) {
        LockManager::ElementId target_elem = available_elements[rnd() % available_elements.size()];
        RWLock::Type lock_type = is_write ? RWLock::Type::kWrite : RWLock::Type::kRead;

#if 0
        std::cerr << "Request lock, operation: " << i << ", tx_id: " << debug::ToString(tx.id)
                  << ", target_elem: " << ::testing::PrintToString(target_elem)
                  << ", lock_type: " << (is_write ? "write" : "read") << std::endl;
#endif
        auto response = lock_manager->RequestLock(target_elem, tx.id, lock_type);

        if (response == LockManager::Response::kAcquired) {
#if 0
          std::cerr << "Acquired, operation: " << i << ", tx_id: " << debug::ToString(tx.id)
                    << ", target_elem: " << ::testing::PrintToString(target_elem)
                    << ", lock_type: " << (is_write ? "write" : "read") << std::endl;
#endif
          tx.held_locks.emplace_back(target_elem);
        } else if (response == LockManager::Response::kWait) {
#if 0
          std::cerr << "Wait, operation: " << i << ", tx_id: " << debug::ToString(tx.id)
                    << ", target_elem: " << ::testing::PrintToString(target_elem)
                    << ", lock_type: " << (is_write ? "write" : "read") << std::endl;
#endif
          tx.held_locks.emplace_back(target_elem);
          tx.is_waiting = true;
        } else if (response == LockManager::Response::kAborted) {
#if 0
          std::cerr << "Aborted, operation: " << i << ", tx_id: " << debug::ToString(tx.id) << std::endl;
#endif
          lock_manager->EndTransaction(tx.id);
          active_tx.erase(active_tx.begin() + idx);
        }
      }
    }
  }

  while (!active_tx.empty()) {
    update_state();
    bool erased_something = false;
    for (size_t i = active_tx.size(); i >= 1; --i) {
      if (!active_tx[i - 1].is_waiting) {
        lock_manager->EndTransaction(active_tx[i - 1].id);
        active_tx.erase(active_tx.begin() + i - 1);
        erased_something = true;
        break;
      }
    }

    if (!erased_something) {
      std::cerr << "active_tx: " << active_tx.size() << std::endl;
      for (const auto& tx : active_tx) {
        std::cerr << "tx_id: " << tx.id << std::endl;
      }
      ASSERT_TRUE(erased_something) << "Deadlock happened";
    }
  }
}

}  // namespace
}  // namespace db::concurrency
