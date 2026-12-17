#pragma once

#include <cstdint>
#include <memory>
#include <optional>

#include "db/storage/frame.h"

namespace db {

class IFreeSpaceMap {
 public:
  virtual std::optional<uint32_t> FindPageWithFreeSpace(uint32_t required_space) const = 0;
  virtual void UpdatePageFreeSpace(uint32_t page_number, uint32_t free_space) = 0;
  virtual void AppendPage() = 0;
  virtual void RemovePage() = 0;

  virtual ~IFreeSpaceMap() = default;
};

class IFsmFrameManager {
 public:
  virtual uint64_t FrameCount() const = 0;

  virtual uint64_t AppendFrame() = 0;
  virtual void DeleteLastFrame() = 0;

  virtual std::shared_ptr<IFrame> GetFrame(uint64_t) = 0;

  virtual ~IFsmFrameManager() = default;
};

std::shared_ptr<IFreeSpaceMap> MakeFreeSpaceMap(std::shared_ptr<IFsmFrameManager> frame_provider,
                                                uint64_t internal_page_size, uint64_t max_depth);

}  // namespace db
