#include "db/access/heap/free_space_map.h"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include "db/common/macro.h"
#include "db/storage/frame.h"

namespace db {

namespace {

class FreeSpaceMap : public IFreeSpaceMap {
 private:
  struct FsmAddress {
    uint64_t level;
    uint64_t position;
  };

 public:
  explicit FreeSpaceMap(std::shared_ptr<IFsmFrameManager> frame_manager, uint32_t page_size, uint64_t max_depth) {
    THROW_NOT_IMPLEMENTED;
  }

  std::optional<uint32_t> FindPageWithFreeSpace(uint32_t required_space) const override { THROW_NOT_IMPLEMENTED; }

  void UpdatePageFreeSpace(uint32_t page_number, uint32_t free_space) override { THROW_NOT_IMPLEMENTED; }

  void AppendPage() override { THROW_NOT_IMPLEMENTED; }

  void RemovePage() override { THROW_NOT_IMPLEMENTED; }

  uint64_t LogicalToPhysical(FsmAddress id) const {
    uint64_t left_leaf_position = id.position;
    for (uint64_t i = 0; i < id.level; ++i) {
      left_leaf_position *= slots_per_page_;
    }

    uint64_t pages = 0;
    for (uint64_t l = 0; l < max_depth_; ++l) {
      pages += left_leaf_position + 1;
      left_leaf_position /= slots_per_page_;
    }

    pages -= id.level;
    return pages - 1;
  }

  FsmAddress GetChild(FsmAddress node, uint16_t slot) const {
    return FsmAddress{.level = node.level - 1u, .position = node.position * slots_per_page_ + slot};
  }

  FsmAddress GetParent(FsmAddress node) const {
    return FsmAddress{.level = node.level + 1, .position = node.position / slots_per_page_};
  }

 private:
  uint8_t OriginalToQuantized(uint32_t space) const { return space * 256 / page_size_; }

  std::shared_ptr<IFsmFrameManager> frame_manager_;
  uint32_t page_size_ = 0;

  uint64_t slots_per_page_ = 0;
  uint32_t max_depth_ = 5;
};

}  // namespace

std::shared_ptr<IFreeSpaceMap> MakeFreeSpaceMap(std::shared_ptr<IFsmFrameManager> frame_manager, uint64_t page_size,
                                                uint64_t max_depth) {
  return std::make_shared<FreeSpaceMap>(frame_manager, static_cast<uint32_t>(page_size), max_depth);
}

}  // namespace db
