#pragma once

#include <coroutine>
#include <cstddef>
#include <deque>
#include <vector>

#include "db/coroutine/task.h"

namespace db::coro {

class Scheduler {
 public:
  Scheduler() = default;
  Scheduler(const Scheduler&) = delete;
  Scheduler& operator=(const Scheduler&) = delete;

  void Spawn(Task<void> task);
  bool RunOne();
  void RunUntilIdle();
  void Run() { RunUntilIdle(); }
  size_t PendingTasks() const { return tasks_.size(); }

  struct YieldAwaiter {
    Scheduler& scheduler;
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<> handle) const { scheduler.Schedule(handle); }
    void await_resume() const noexcept {}
  };

  YieldAwaiter Yield() { return {*this}; }
  void Schedule(std::coroutine_handle<> handle);

 private:
  bool ResumeOne();
  void CollectCompleted();

  std::vector<Task<void>> tasks_;
  std::deque<std::coroutine_handle<>> ready_;
};

}  // namespace db::coro
