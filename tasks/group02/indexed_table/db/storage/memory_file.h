#pragma once

#include <cstring>

#include "db/storage/file.h"

namespace db {

class MemoryFile : public IFile {
 public:
  std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const override {
    if (offset + bytes > storage_.size()) {
      throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": failed to read " + std::to_string(bytes) +
                               " bytes from offset " + std::to_string(offset) + " (file size is " +
                               std::to_string(storage_.size()) + ")");
    }
    std::vector<uint8_t> result(bytes);
    std::memcpy(result.data(), storage_.data() + offset, bytes);
    return result;
  }

  void Write(uint64_t offset, const uint8_t* data, uint64_t size) override {
    if (storage_.size() < offset + size) {
      storage_.resize(offset + size);
    }
    std::memcpy(storage_.data() + offset, data, size);
  }

  void Truncate(uint64_t size) override { storage_.resize(size); }

  uint64_t Size() const override { return storage_.size(); }

 private:
  std::vector<uint8_t> storage_;
};

}  // namespace db
