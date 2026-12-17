#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "db/storage/file.h"

namespace db {

class DirectFile : public IFile {
 public:
  static constexpr uint64_t kAlignment = 4096;

  explicit DirectFile(const std::string& path);
  ~DirectFile() override;

  DirectFile(const DirectFile&) = delete;
  DirectFile& operator=(const DirectFile&) = delete;

  std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const override;
  void Write(uint64_t offset, const uint8_t* data, uint64_t size) override;
  void Truncate(uint64_t size) override;
  uint64_t Size() const override;

 private:
  std::string path_;
  int fd_;
  std::atomic<uint64_t> size_;
};

}  // namespace db
