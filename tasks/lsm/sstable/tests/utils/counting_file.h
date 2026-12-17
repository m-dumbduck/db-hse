#pragma once

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "db/storage/file.h"

namespace db {

// IFile decorator that records every Read/Write (offset, size). Used to check how much IO an operation does.
class CountingFile : public IFile {
 public:
  explicit CountingFile(std::shared_ptr<IFile> inner) : inner_(std::move(inner)) {}

  std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const override {
    reads.emplace_back(offset, bytes);
    return inner_->Read(offset, bytes);
  }

  void Write(uint64_t offset, const uint8_t* data, uint64_t size) override {
    writes.emplace_back(offset, size);
    inner_->Write(offset, data, size);
  }

  void Truncate(uint64_t size) override { inner_->Truncate(size); }

  uint64_t Size() const override { return inner_->Size(); }

  uint64_t BytesRead() const {
    uint64_t total = 0;
    for (const auto& [offset, size] : reads) {
      total += size;
    }
    return total;
  }

  uint64_t BytesWritten() const {
    uint64_t total = 0;
    for (const auto& [offset, size] : writes) {
      total += size;
    }
    return total;
  }

  void ResetCounters() {
    reads.clear();
    writes.clear();
  }

  mutable std::vector<std::pair<uint64_t, uint64_t>> reads;
  mutable std::vector<std::pair<uint64_t, uint64_t>> writes;

 private:
  std::shared_ptr<IFile> inner_;
};

}  // namespace db
