#pragma once

#include <cstdint>
#include <memory>
#include <unordered_set>
#include <vector>

#include "db/access/btree/btree.h"
#include "db/storage/buffer_pool.h"
#include "db/storage/file.h"
#include "db/storage/frame_provider.h"
#include "db/storage/memory_frame.h"
#include "db/storage/multiplexed_frame_provider.h"

namespace db {

class BTreeMemoryFrameProvider : public IBTreeFrameManager {
 public:
  explicit BTreeMemoryFrameProvider(uint32_t page_size) : page_size_(page_size) {}

  uint64_t CreateFrame() override;
  void DeleteFrame(uint64_t frame_id) override;
  std::shared_ptr<IFrame> GetFrame(uint64_t frame_id) override;

  uint64_t FrameCount() const { return frame_count_; }

 private:
  std::vector<std::shared_ptr<MemoryFrame>> frames_;
  uint32_t page_size_;
  uint64_t frame_count_ = 0;
};

class BTreeDiskFrameProvider : public IBTreeFrameManager {
 public:
  BTreeDiskFrameProvider(std::shared_ptr<SlicedFile> file, std::shared_ptr<MultiplexedFrameProvider> frame_dispatcher,
                         std::shared_ptr<IBufferPool> buffer_pool, uint16_t namespace_id);
  ~BTreeDiskFrameProvider() override;

  uint64_t CreateFrame() override;
  void DeleteFrame(uint64_t frame_id) override;
  std::shared_ptr<IFrame> GetFrame(uint64_t frame_id) override;

 private:
  std::shared_ptr<SlicedFile> file_;
  std::shared_ptr<MultiplexedFrameProvider> frame_dispatcher_;
  std::shared_ptr<IBufferPool> buffer_pool_;
  uint16_t namespace_id_;
  std::unordered_set<uint64_t> deleted_frames_;
};

}  // namespace db
