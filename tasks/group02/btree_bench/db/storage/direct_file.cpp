#include "db/storage/direct_file.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace db {

namespace {

std::string Errno() { return std::string(std::strerror(errno)); }

struct FreeDeleter {
  void operator()(uint8_t* data) const { std::free(data); }
};

// O_DIRECT requires the user buffer to be aligned as well, which std::vector doesn't guarantee.
std::unique_ptr<uint8_t, FreeDeleter> AllocateAligned(uint64_t size) {
  auto* data = static_cast<uint8_t*>(std::aligned_alloc(DirectFile::kAlignment, size));
  if (data == nullptr) {
    throw std::bad_alloc();
  }
  return std::unique_ptr<uint8_t, FreeDeleter>(data);
}

void CheckAligned(const std::string& path, uint64_t offset, uint64_t size) {
  if (offset % DirectFile::kAlignment != 0 || size % DirectFile::kAlignment != 0) {
    throw std::invalid_argument("DirectFile '" + path + "': offset " + std::to_string(offset) + " and size " +
                                std::to_string(size) + " must be multiples of " +
                                std::to_string(DirectFile::kAlignment));
  }
}

}  // namespace

DirectFile::DirectFile(const std::string& path) : path_(path) {
  int flags = O_RDWR | O_CREAT;
#ifdef __linux__
  flags |= O_DIRECT;
#endif
  fd_ = ::open(path.c_str(), flags, 0644);
  if (fd_ < 0) {
    throw std::runtime_error("DirectFile: failed to open '" + path + "': " + Errno());
  }
#ifdef __APPLE__
  if (::fcntl(fd_, F_NOCACHE, 1) != 0) {
    ::close(fd_);
    throw std::runtime_error("DirectFile: failed to disable caching for '" + path + "': " + Errno());
  }
#endif
  struct stat st;
  if (::fstat(fd_, &st) != 0) {
    ::close(fd_);
    throw std::runtime_error("DirectFile: fstat failed on '" + path + "': " + Errno());
  }
  size_ = static_cast<uint64_t>(st.st_size);
}

DirectFile::~DirectFile() { ::close(fd_); }

std::vector<uint8_t> DirectFile::Read(uint64_t offset, uint64_t bytes) const {
  CheckAligned(path_, offset, bytes);
  auto buffer = AllocateAligned(bytes);
  uint64_t done = 0;
  while (done < bytes) {
    ssize_t n = ::pread(fd_, buffer.get() + done, bytes - done, static_cast<off_t>(offset + done));
    if (n < 0) {
      throw std::runtime_error("DirectFile: read failed on '" + path_ + "': " + Errno());
    }
    if (n == 0) {
      throw std::runtime_error("DirectFile: unexpected EOF reading '" + path_ + "' at offset " +
                               std::to_string(offset + done));
    }
    done += static_cast<uint64_t>(n);
  }
  return std::vector<uint8_t>(buffer.get(), buffer.get() + bytes);
}

void DirectFile::Write(uint64_t offset, const uint8_t* data, uint64_t size) {
  CheckAligned(path_, offset, size);
  auto buffer = AllocateAligned(size);
  std::memcpy(buffer.get(), data, size);
  uint64_t done = 0;
  while (done < size) {
    ssize_t n = ::pwrite(fd_, buffer.get() + done, size - done, static_cast<off_t>(offset + done));
    if (n < 0) {
      throw std::runtime_error("DirectFile: write failed on '" + path_ + "': " + Errno());
    }
    done += static_cast<uint64_t>(n);
  }
  uint64_t end = offset + size;
  uint64_t current = size_.load();
  while (current < end && !size_.compare_exchange_weak(current, end)) {
  }
}

void DirectFile::Truncate(uint64_t size) {
  if (::ftruncate(fd_, static_cast<off_t>(size)) != 0) {
    throw std::runtime_error("DirectFile: truncate failed on '" + path_ + "': " + Errno());
  }
  size_ = size;
}

uint64_t DirectFile::Size() const { return size_.load(); }

}  // namespace db
