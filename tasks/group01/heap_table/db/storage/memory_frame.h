#pragma once

#include <vector>

#include "db/storage/frame.h"

namespace db {

class MemoryFrame : public IFrame {
 public:
  explicit MemoryFrame(std::vector<uint8_t> storage) : storage_(std::move(storage)) {}

  uint8_t* Data() override { return reinterpret_cast<uint8_t*>(storage_.data()); }
  uint64_t Size() override { return storage_.size(); }

  void MarkDirty() override { is_dirty_ = true; }

  bool is_dirty_ = false;
  std::vector<uint8_t> storage_;
};

}  // namespace db
