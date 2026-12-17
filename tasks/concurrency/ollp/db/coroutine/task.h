#pragma once

#include <coroutine>
#include <exception>
#include <optional>
#include <utility>

namespace db::coro {

namespace detail {
template <class T>
struct TaskResult {
  std::optional<T> value;

  void return_value(T result) { value.emplace(std::move(result)); }
  T TakeResult() { return std::move(*value); }
};

template <>
struct TaskResult<void> {
  void return_void() {}
  void TakeResult() {}
};
}  // namespace detail

template <class T = void>
class [[nodiscard]] Task {
 public:
  struct promise_type : detail::TaskResult<T> {
    std::exception_ptr error;
    std::coroutine_handle<> continuation = std::noop_coroutine();

    Task get_return_object() { return Task{Handle::from_promise(*this)}; }
    std::suspend_always initial_suspend() noexcept { return {}; }
    void unhandled_exception() noexcept { error = std::current_exception(); }

    struct FinalAwaiter {
      bool await_ready() const noexcept { return false; }
      std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> handle) const noexcept {
        return handle.promise().continuation;
      }
      void await_resume() const noexcept {}
    };

    FinalAwaiter final_suspend() noexcept { return {}; }
  };

  using Handle = std::coroutine_handle<promise_type>;

  Task(Task&& other) noexcept : handle_(std::exchange(other.handle_, {})) {}
  Task& operator=(Task&& other) noexcept {
    if (this != &other) {
      if (handle_) {
        handle_.destroy();
      }
      handle_ = std::exchange(other.handle_, {});
    }
    return *this;
  }
  Task(const Task&) = delete;
  Task& operator=(const Task&) = delete;
  ~Task() {
    if (handle_) {
      handle_.destroy();
    }
  }

  class Awaiter {
   public:
    explicit Awaiter(Handle handle) : handle_(handle) {}
    Awaiter(const Awaiter&) = delete;
    ~Awaiter() { handle_.destroy(); }

    bool await_ready() const noexcept { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> parent) noexcept {
      handle_.promise().continuation = parent;
      return handle_;
    }
    T await_resume() {
      if (handle_.promise().error) {
        std::rethrow_exception(handle_.promise().error);
      }
      return handle_.promise().TakeResult();
    }

   private:
    Handle handle_;
  };

  Awaiter operator co_await() && { return Awaiter{std::exchange(handle_, {})}; }

 private:
  friend class Scheduler;
  explicit Task(Handle handle) : handle_(handle) {}
  Handle handle_;
};

}  // namespace db::coro
