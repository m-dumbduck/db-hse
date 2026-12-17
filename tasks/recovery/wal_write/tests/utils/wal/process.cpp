#include "tests/utils/wal/process.h"

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace db::test {

namespace {

std::string Errno() { return std::strerror(errno); }

int WaitForStatus(pid_t pid, int options, std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    int status = 0;
    const pid_t result = ::waitpid(pid, &status, options | WNOHANG);
    if (result == pid) {
      return status;
    }
    if (result < 0 && errno != EINTR) {
      throw std::runtime_error("waitpid failed: " + Errno());
    }
    ::usleep(10'000);
  }
  throw std::runtime_error("Timed out waiting for child process");
}

}  // namespace

TemporaryDirectory::TemporaryDirectory() {
  std::string pattern = (std::filesystem::temp_directory_path() / "ondatra-wal-XXXXXX").string();
  std::vector<char> writable(pattern.begin(), pattern.end());
  writable.push_back('\0');
  const char* created = ::mkdtemp(writable.data());
  if (created == nullptr) {
    throw std::runtime_error("mkdtemp failed: " + Errno());
  }
  path_ = created;
}

TemporaryDirectory::~TemporaryDirectory() {
  std::error_code error;
  std::filesystem::remove_all(path_, error);
}

std::string TemporaryDirectory::Path(const std::string& filename) const {
  return (std::filesystem::path(path_) / filename).string();
}

pid_t StartChild(const std::function<void()>& work) {
  const pid_t pid = ::fork();
  if (pid < 0) {
    throw std::runtime_error("fork failed: " + Errno());
  }
  if (pid == 0) {
    try {
      work();
      ::_exit(0);
    } catch (...) {
      ::_exit(1);
    }
  }
  return pid;
}

void WaitUntilStopped(pid_t pid, std::chrono::milliseconds timeout) {
  int status = 0;
  try {
    status = WaitForStatus(pid, WUNTRACED, timeout);
  } catch (...) {
    // Do not leave a hung child behind: it would keep the test output pipe open.
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
    throw;
  }
  if (WIFSTOPPED(status) && WSTOPSIG(status) == SIGSTOP) {
    return;
  }
  if (WIFSTOPPED(status)) {
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
  }
  throw std::runtime_error("Child process did not stop with SIGSTOP");
}

void KillAndWait(pid_t pid) {
  if (::kill(pid, SIGKILL) != 0) {
    throw std::runtime_error("kill failed: " + Errno());
  }
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      throw std::runtime_error("waitpid failed: " + Errno());
    }
  }
  if (!WIFSIGNALED(status) || WTERMSIG(status) != SIGKILL) {
    throw std::runtime_error("Child process was not killed with SIGKILL");
  }
}

void WaitUntilExited(pid_t pid, std::chrono::milliseconds timeout) {
  const int status = WaitForStatus(pid, 0, timeout);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    throw std::runtime_error("Child process failed");
  }
}

}  // namespace db::test
