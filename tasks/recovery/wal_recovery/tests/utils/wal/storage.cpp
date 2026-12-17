#include "tests/utils/wal/storage.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace db::test {

namespace {

constexpr uint8_t kPut = 1;
constexpr uint8_t kDelete = 2;
constexpr uint64_t kMaxEntrySize = 1ULL << 30;

std::string Errno() { return std::strerror(errno); }

void AppendUint64(std::vector<uint8_t>& output, uint64_t value) {
  for (size_t i = 0; i < sizeof(value); ++i) {
    output.push_back(static_cast<uint8_t>(value >> (i * 8)));
  }
}

uint64_t ReadUint64(const std::vector<uint8_t>& input, size_t& position) {
  if (input.size() - position < sizeof(uint64_t)) {
    throw std::runtime_error("Invalid persistent storage entry");
  }
  uint64_t result = 0;
  for (size_t i = 0; i < sizeof(uint64_t); ++i) {
    result |= static_cast<uint64_t>(input[position++]) << (i * 8);
  }
  return result;
}

void AppendBytes(std::vector<uint8_t>& output, const std::vector<uint8_t>& value) {
  AppendUint64(output, value.size());
  output.insert(output.end(), value.begin(), value.end());
}

std::vector<uint8_t> ReadBytes(const std::vector<uint8_t>& input, size_t& position, size_t limit) {
  if (limit > input.size() || position > limit || limit - position < sizeof(uint64_t)) {
    throw std::runtime_error("Invalid persistent storage byte string");
  }

  uint64_t size = 0;
  for (size_t i = 0; i < sizeof(uint64_t); ++i) {
    size |= static_cast<uint64_t>(input[position++]) << (i * 8);
  }
  if (size > kMaxEntrySize || size > limit - position) {
    throw std::runtime_error("Invalid persistent storage byte string");
  }
  const auto begin = input.begin() + static_cast<std::ptrdiff_t>(position);
  const auto end = begin + static_cast<std::ptrdiff_t>(size);
  position += size;
  return {begin, end};
}

void WriteAll(int fd, const std::vector<uint8_t>& data, const std::string& path) {
  size_t written = 0;
  while (written < data.size()) {
    const ssize_t result = ::write(fd, data.data() + written, data.size() - written);
    if (result < 0) {
      if (errno == EINTR) {
        continue;
      }
      throw std::runtime_error("Failed to write persistent storage '" + path + "': " + Errno());
    }
    if (result == 0) {
      throw std::runtime_error("Failed to write persistent storage '" + path + "': write returned zero");
    }
    written += static_cast<size_t>(result);
  }

  while (::fsync(fd) != 0) {
    if (errno == EINTR) {
      continue;
    }
    throw std::runtime_error("Failed to sync persistent storage '" + path + "': " + Errno());
  }
}

std::vector<uint8_t> ReadAll(int fd, const std::string& path) {
  struct stat stat_buffer{};
  if (::fstat(fd, &stat_buffer) != 0) {
    throw std::runtime_error("Failed to stat persistent storage '" + path + "': " + Errno());
  }

  std::vector<uint8_t> data(static_cast<size_t>(stat_buffer.st_size));
  size_t read = 0;
  while (read < data.size()) {
    const ssize_t result = ::pread(fd, data.data() + read, data.size() - read, static_cast<off_t>(read));
    if (result < 0) {
      if (errno == EINTR) {
        continue;
      }
      throw std::runtime_error("Failed to read persistent storage '" + path + "': " + Errno());
    }
    if (result == 0) {
      data.resize(read);
      break;
    }
    read += static_cast<size_t>(result);
  }
  return data;
}

class PersistentStorage final : public IPersistentStorage {
 public:
  PersistentStorage(std::string data_file, PersistentStorageOptions options)
      : data_file_(std::move(data_file)), options_(options) {
    fd_ = ::open(data_file_.c_str(), O_RDWR | O_CREAT | O_APPEND, 0644);
    if (fd_ < 0) {
      throw std::runtime_error("Failed to open persistent storage '" + data_file_ + "': " + Errno());
    }
    try {
      Load();
    } catch (...) {
      ::close(fd_);
      fd_ = -1;
      throw;
    }
  }

  ~PersistentStorage() override {
    if (fd_ >= 0) {
      ::close(fd_);
    }
  }

  std::optional<Value> Get(const Key& key) const override {
    const auto it = values_.find(key);
    if (it == values_.end()) {
      return std::nullopt;
    }
    return it->second;
  }

  void Put(const Key& key, const Value& value) override {
    BeforeWrite();
    AppendEntry(kPut, key, value);
    values_[key] = value;
  }

  void Delete(const Key& key) override {
    BeforeWrite();
    AppendEntry(kDelete, key, std::nullopt);
    values_.erase(key);
  }

 private:
  void Load() {
    const std::vector<uint8_t> data = ReadAll(fd_, data_file_);
    size_t position = 0;
    while (position < data.size()) {
      if (data.size() - position < sizeof(uint64_t)) {
        break;
      }
      const uint64_t payload_size = ReadUint64(data, position);
      if (payload_size > kMaxEntrySize) {
        throw std::runtime_error("Persistent storage entry is too large");
      }
      if (payload_size > data.size() - position) {
        break;
      }

      const size_t limit = position + payload_size;
      if (position == limit) {
        throw std::runtime_error("Empty persistent storage entry");
      }
      const uint8_t type = data[position++];
      const Key key = ReadBytes(data, position, limit);
      if (type == kPut) {
        values_[key] = ReadBytes(data, position, limit);
      } else if (type == kDelete) {
        values_.erase(key);
      } else {
        throw std::runtime_error("Unknown persistent storage entry type");
      }
      if (position != limit) {
        throw std::runtime_error("Trailing bytes in persistent storage entry");
      }
    }
  }

  void BeforeWrite() {
    ++write_count_;
    if (options_.stop_before_write == write_count_) {
      std::raise(SIGSTOP);
    }
  }

  void AppendEntry(uint8_t type, const Key& key, const std::optional<Value>& value) {
    std::vector<uint8_t> payload{type};
    AppendBytes(payload, key);
    if (value.has_value()) {
      AppendBytes(payload, *value);
    }

    std::vector<uint8_t> entry;
    entry.reserve(sizeof(uint64_t) + payload.size());
    AppendUint64(entry, payload.size());
    entry.insert(entry.end(), payload.begin(), payload.end());
    WriteAll(fd_, entry, data_file_);
  }

  std::string data_file_;
  PersistentStorageOptions options_;
  int fd_ = -1;
  size_t write_count_ = 0;
  std::map<Key, Value> values_;
};

class DatabaseCache final : public IDatabaseCache {
 public:
  explicit DatabaseCache(size_t capacity) : capacity_(capacity) {}

  CacheLookup Lookup(const Key& key) const override {
    const auto it = entries_.find(key);
    if (it == entries_.end()) {
      return CacheLookup{.status = CacheLookupStatus::kMiss, .value = std::nullopt};
    }
    if (!it->second.has_value()) {
      return CacheLookup{.status = CacheLookupStatus::kDeleted, .value = std::nullopt};
    }
    return CacheLookup{.status = CacheLookupStatus::kValue, .value = it->second};
  }

  bool Put(const Key& key, const Value& value) override {
    if (!entries_.contains(key) && entries_.size() >= capacity_) {
      return false;
    }
    entries_[key] = value;
    return true;
  }

  bool Delete(const Key& key) override {
    if (!entries_.contains(key) && entries_.size() >= capacity_) {
      return false;
    }
    entries_[key] = std::nullopt;
    return true;
  }

  void Flush(const std::shared_ptr<IPersistentStorage>& storage) override {
    for (const auto& [key, value] : entries_) {
      if (value.has_value()) {
        storage->Put(key, *value);
      } else {
        storage->Delete(key);
      }
    }
    entries_.clear();
  }

 private:
  size_t capacity_;
  std::map<Key, std::optional<Value>> entries_;
};

}  // namespace

std::shared_ptr<IPersistentStorage> MakePersistentStorage(const std::string& data_file,
                                                          PersistentStorageOptions options) {
  return std::make_shared<PersistentStorage>(data_file, options);
}

std::shared_ptr<IDatabaseCache> MakeDatabaseCache(size_t capacity) { return std::make_shared<DatabaseCache>(capacity); }

}  // namespace db::test
