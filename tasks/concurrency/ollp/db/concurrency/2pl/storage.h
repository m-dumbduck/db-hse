#pragma once

#include <map>
#include <optional>
#include <utility>

#include "db/concurrency/2pl/async_lock_manager.h"

namespace db::concurrency::two_pl {

class IStorage {
 public:
  virtual ~IStorage() = default;
  virtual coro::Task<std::optional<Value>> Read(Key key) = 0;
  virtual coro::Task<void> Write(Key key, std::optional<Value> value) = 0;
};

class MemoryStorage : public IStorage {
 public:
  explicit MemoryStorage(coro::Scheduler& scheduler, std::map<Key, Value> initial = {})
      : scheduler_(scheduler), data_(std::move(initial)) {}

  coro::Task<std::optional<Value>> Read(Key key) override {
    co_await scheduler_.Yield();
    auto it = data_.find(key);
    if (it == data_.end()) {
      co_return std::nullopt;
    }
    co_return it->second;
  }

  coro::Task<void> Write(Key key, std::optional<Value> value) override {
    co_await scheduler_.Yield();
    if (value) {
      data_.insert_or_assign(std::move(key), std::move(*value));
    } else {
      data_.erase(key);
    }
  }

  std::map<Key, Value> Snapshot() const { return data_; }

 private:
  coro::Scheduler& scheduler_;
  std::map<Key, Value> data_;
};

}  // namespace db::concurrency::two_pl
