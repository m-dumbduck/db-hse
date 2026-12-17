#pragma once

#include <coroutine>
#include <memory>
#include <utility>

#include "db/coroutine/scheduler.h"

namespace db::coro {

class Event {
 private:
  struct State {
    explicit State(Scheduler& executor) : scheduler(executor) {}
    Scheduler& scheduler;
    bool set = false;
    std::coroutine_handle<> waiter;
  };

 public:
  explicit Event(Scheduler& scheduler) : state_(std::make_shared<State>(scheduler)) {}

  class Awaiter {
   public:
    explicit Awaiter(std::shared_ptr<State> state) : state_(std::move(state)) {}
    Awaiter(const Awaiter&) = delete;
    ~Awaiter() {
      if (state_->waiter == handle_) {
        state_->waiter = {};
      }
    }
    bool await_ready() const noexcept { return state_->set; }
    void await_suspend(std::coroutine_handle<> handle) {
      handle_ = handle;
      state_->waiter = handle;
    }
    void await_resume() const noexcept {}

   private:
    std::shared_ptr<State> state_;
    std::coroutine_handle<> handle_;
  };

  Awaiter Wait() { return Awaiter{state_}; }

  void Set() {
    state_->set = true;
    if (auto handle = std::exchange(state_->waiter, {})) {
      state_->scheduler.Schedule(handle);
    }
  }

 private:
  std::shared_ptr<State> state_;
};

}  // namespace db::coro
