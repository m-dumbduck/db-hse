#include "db/coroutine/scheduler.h"

#include <algorithm>
#include <exception>

namespace db::coro {

void Scheduler::Spawn(Task<void> task) {
  auto handle = task.handle_;
  tasks_.push_back(std::move(task));
  Schedule(handle);
}

void Scheduler::Schedule(std::coroutine_handle<> handle) { ready_.push_back(handle); }

void Scheduler::CollectCompleted() {
  std::exception_ptr first_error;
  std::erase_if(tasks_, [&](auto& task) {
    if (!task.handle_.done()) {
      return false;
    }
    if (!first_error && task.handle_.promise().error) {
      first_error = task.handle_.promise().error;
    }
    return true;
  });
  if (first_error) {
    std::rethrow_exception(first_error);
  }
}

bool Scheduler::ResumeOne() {
  if (ready_.empty()) {
    return false;
  }
  auto handle = ready_.front();
  ready_.pop_front();
  handle.resume();
  return true;
}

bool Scheduler::RunOne() {
  if (!ResumeOne()) {
    return false;
  }
  CollectCompleted();
  return true;
}

void Scheduler::RunUntilIdle() {
  while (ResumeOne()) {
  }
  CollectCompleted();
}

}  // namespace db::coro
