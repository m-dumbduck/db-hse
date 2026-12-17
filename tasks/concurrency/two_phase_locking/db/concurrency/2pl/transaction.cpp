#include "db/concurrency/2pl/transaction.h"

#include <cassert>
#include <set>
#include <utility>
#include <vector>

#include "db/common/macro.h"

namespace db::concurrency::two_pl {


namespace {


class Transaction : public ITransaction {
 public:
  Transaction(AsyncLockManager& locks, IStorage& storage) : locks_(locks), storage_(storage), id_(locks_.Begin()) {
  }
  
  coro::Task<std::optional<Value>> Read(Key key) override {
    co_await AcquireIfNeed(key, LockType::kRead);
    co_return co_await storage_.Read(key);
  }

  coro::Task<std::optional<Value>> ReadForUpdate(Key key) override {
    co_await AcquireIfNeed(key, LockType::kWrite);
    co_return co_await storage_.Read(key);
  }

  coro::Task<void> Write(Key key, Value value) override {
    co_await AcquireIfNeed(key, LockType::kWrite);
    auto previous = co_await storage_.Read(key);
    undo_log_.emplace_back(key, previous);
    co_await storage_.Write(key, value);
  }

  coro::Task<void> Commit() override{
    locks_.End(id_);
    co_return;
  }

  coro::Task<void> Abort() override{
    if (finished_) {
      co_return;
    }
    while (!undo_log_.empty()) {
      const auto& [key, previous] = undo_log_.back();
      co_await storage_.Write(key, previous);
      undo_log_.pop_back();
    }
    locks_.End(id_);
    finished_ = true;
    co_return;
  }
 

 private:
  AsyncLockManager& locks_;
  IStorage& storage_;
  TransactionId id_;
  std::vector<std::pair<Key, std::optional<Value>>> undo_log_;
  std::map<Key, LockType> held_locks_;
  bool finished_ = false;

  coro::Task<void> AcquireIfNeed(const Key& key, LockType type) {
    auto it = held_locks_.find(key);
    if (it == held_locks_.end()) {
        co_await locks_.Acquire(id_, key, type);
        held_locks_.emplace(key, type);
    }
  }
};





}




std::unique_ptr<ITransaction> MakeTransaction(AsyncLockManager& locks, IStorage& storage) {
  return std::make_unique<Transaction>(locks, storage);
}

}  // namespace db::concurrency::two_pl
