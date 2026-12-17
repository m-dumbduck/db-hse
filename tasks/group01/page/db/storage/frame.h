#pragma once

#include <cstdint>
#include <memory>

#include "db/storage/file.h"

namespace db {

class IFrame {
 public:
  virtual uint8_t* Data() = 0;
  virtual uint64_t Size() = 0;

  virtual void MarkDirty() = 0;

  virtual ~IFrame() = default;
};

class SavingFrame : public IFrame {
 public:
  explicit SavingFrame(std::shared_ptr<IFrame> frame, std::shared_ptr<SlicedFile> file, uint32_t page_id)
      : frame_(frame), file_(file), page_id_(page_id) {}

  uint8_t* Data() override { return frame_->Data(); }
  uint64_t Size() override { return frame_->Size(); }

  void MarkDirty() override { is_dirty_ = true; }

  ~SavingFrame() { Save(); }

 private:
  void Save() {
    if (is_dirty_) {
      file_->WritePage(page_id_, frame_->Data());
      is_dirty_ = false;
    }
  }

  std::shared_ptr<IFrame> frame_;
  std::shared_ptr<SlicedFile> file_;
  uint32_t page_id_;

  bool is_dirty_ = false;
};

struct FrameId {
  uint16_t table_id : 16;
  uint64_t page_id : 48;
};
static_assert(sizeof(FrameId) == 8);

}  // namespace db
