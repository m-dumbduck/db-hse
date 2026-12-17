#include "db/wal/stable_log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>

#include "db/common/macro.h"

namespace db {

namespace {

std::string Errno() { return std::strerror(errno); }

}  // namespace

StableLog::StableLog(const std::string& wal_file) : wal_file_(wal_file) {
  fd_ = ::open(wal_file_.c_str(), O_RDWR | O_CREAT | O_APPEND, 0644);
}

StableLog::~StableLog() {
  if (fd_ >= 0) {
    ::close(fd_);
  }
}

void StableLog::Append(const std::vector<uint8_t>& data) {
  ::write(fd_, data.data(), data.size());
  ::fsync(fd_);
}

void StableLog::Truncate() {
  ::ftruncate(fd_, 0);
  ::fsync(fd_);
}

std::vector<uint8_t> StableLog::ReadAll() const {
  struct stat info;
  ::fstat(fd_, &info);
  std::vector<uint8_t> data(info.st_size);
  ::pread(fd_, data.data(), data.size(), 0);
  return data;
}

}  // namespace db
