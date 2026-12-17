#pragma once

#include "db/storage/file.h"
#include "db/storage/memory_frame.h"
namespace db {

class IFrameProvider {
 public:
  virtual std::shared_ptr<IFrame> GetFrame(FrameId) = 0;

  // Call before deleting a page, after releasing all external references to its frame.
  // The cached frame is removed and its slot can be reused
  virtual void Invalidate(FrameId) {}

  virtual ~IFrameProvider() = default;
};

class FileFrameProvider : public IFrameProvider {
 public:
  explicit FileFrameProvider(std::shared_ptr<SlicedFile> file) : file_(file) {}

  std::shared_ptr<IFrame> GetFrame(FrameId id) override {
    if (file_->PageCount() <= id.page_id) {
      return nullptr;
    }
    std::vector<uint8_t> data = file_->ReadPage(id.page_id);
    auto memory_frame = std::make_shared<MemoryFrame>(std::move(data));
    uint64_t page_id = id.page_id;
    return std::make_shared<SavingFrame>(memory_frame, file_, page_id);
  }

 private:
  std::shared_ptr<SlicedFile> file_;
};

}  // namespace db
