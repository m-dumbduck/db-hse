#pragma once

#include <sys/types.h>

#include <chrono>
#include <functional>
#include <string>

namespace db::test {

class TemporaryDirectory {
 public:
  TemporaryDirectory();
  ~TemporaryDirectory();

  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

  std::string Path(const std::string& filename) const;

 private:
  std::string path_;
};

pid_t StartChild(const std::function<void()>& work);
void WaitUntilStopped(pid_t pid, std::chrono::milliseconds timeout = std::chrono::seconds(100));
void KillAndWait(pid_t pid);
void WaitUntilExited(pid_t pid, std::chrono::milliseconds timeout = std::chrono::seconds(100));

}  // namespace db::test
