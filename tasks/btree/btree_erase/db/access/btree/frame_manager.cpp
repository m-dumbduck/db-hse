#include "db/access/btree/frame_manager.h"

#include <utility>

namespace db {

uint64_t BTreeMemoryFrameProvider::CreateFrame() {
  ++frame_count_;
  frames_.push_back(std::make_shared<MemoryFrame>(std::vector<uint8_t>(page_size_, 0)));
  return frames_.size() - 1;
}

void BTreeMemoryFrameProvider::DeleteFrame(uint64_t frame_id) {
  if (frame_id < frames_.size() && frames_[frame_id]) {
    --frame_count_;
    frames_[frame_id] = nullptr;
  }
}

std::shared_ptr<IFrame> BTreeMemoryFrameProvider::GetFrame(uint64_t frame_id) {
  if (frame_id >= frames_.size()) {
    return nullptr;
  }
  return frames_[frame_id];
}

BTreeDiskFrameProvider::BTreeDiskFrameProvider(std::shared_ptr<SlicedFile> file,
                                               std::shared_ptr<MultiplexedFrameProvider> frame_dispatcher,
                                               std::shared_ptr<IBufferPool> buffer_pool, uint16_t namespace_id)
    : file_(std::move(file)),
      frame_dispatcher_(std::move(frame_dispatcher)),
      buffer_pool_(std::move(buffer_pool)),
      namespace_id_(namespace_id) {
  frame_dispatcher_->AddFile(namespace_id_, file_);
}

BTreeDiskFrameProvider::~BTreeDiskFrameProvider() { frame_dispatcher_->RemoveFile(namespace_id_); }

uint64_t BTreeDiskFrameProvider::CreateFrame() {
  file_->AppendPage();
  return file_->PageCount() - 1;
}

void BTreeDiskFrameProvider::DeleteFrame(uint64_t frame_id) {
  if (frame_id < file_->PageCount()) {
    deleted_frames_.insert(frame_id);
  }
}

std::shared_ptr<IFrame> BTreeDiskFrameProvider::GetFrame(uint64_t frame_id) {
  if (frame_id >= file_->PageCount() || deleted_frames_.contains(frame_id)) {
    return nullptr;
  }
  return buffer_pool_->GetFrame(FrameId{.table_id = namespace_id_, .page_id = frame_id});
}

}  // namespace db
