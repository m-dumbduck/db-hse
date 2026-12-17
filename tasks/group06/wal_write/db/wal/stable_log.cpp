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

StableLog::StableLog(const std::string& wal_file) : wal_file_(wal_file) { THROW_NOT_IMPLEMENTED; }

StableLog::~StableLog() {
  if (fd_ >= 0) {
    ::close(fd_);
  }
}

void StableLog::Append(const std::vector<uint8_t>& data) { THROW_NOT_IMPLEMENTED; }

void StableLog::Truncate() { THROW_NOT_IMPLEMENTED; }

std::vector<uint8_t> StableLog::ReadAll() const { THROW_NOT_IMPLEMENTED; }

}  // namespace db
