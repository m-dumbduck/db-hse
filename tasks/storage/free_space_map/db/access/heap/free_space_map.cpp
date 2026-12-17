#include "db/access/heap/free_space_map.h"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>
#include <cstring>

#include "db/common/macro.h"
#include "db/storage/frame.h"

namespace db {

namespace {

class FreeSpaceMap : public IFreeSpaceMap {
 private:
  struct FsmAddress {
    uint64_t level;
    uint64_t local_position;
    uint64_t fsm_index;
    uint64_t datapage_index;
  };

 public:
  explicit FreeSpaceMap(std::shared_ptr<IFsmFrameManager> frame_manager, uint32_t page_size, uint64_t max_depth)
      : frame_manager_(frame_manager), page_size_(page_size), max_depth_(max_depth), slots_per_page_(page_size), quantization_(page_size_ / 256) {
    powers_.resize(max_depth + 1);
    powers_[0] = 1;
    for (uint32_t i = 1; i <= max_depth; i++) {
      powers_[i] = powers_[i - 1] * slots_per_page_;
    }
    n_datapages_ = 0;
    if (frame_manager_->FrameCount() > 0) {
      std::memcpy(&n_datapages_, frame_manager_->GetFrame(0)->Data() + page_size_ - sizeof(uint64_t), sizeof(uint64_t));
    }
  }

  std::optional<uint32_t> FindPageWithFreeSpace(uint32_t required_space) const override {
    if (n_datapages_ == 0) {
      return std::nullopt;
    }
    FsmAddress address={.level=1, .local_position=0, .fsm_index=0, .datapage_index=0};
    for (; address.level <= max_depth_; address.level++) {
      auto frame = frame_manager_->GetFrame(address.fsm_index);
      bool found = false;
      for (uint32_t i = 0; i < slots_per_page_ - DiffHeadNode(address.level) && address.datapage_index + i < n_datapages_; i++) {
        uint8_t a = frame->Data()[i];
        if (frame->Data()[i] >= (required_space + quantization_ - 1) / quantization_) {
          address.local_position = i;
          found = true;
          break;
        }
      }
      if (!found) {
        return std::nullopt;
      }
      address.fsm_index += (powers_[max_depth_ - address.level] - 1) / (slots_per_page_ - 1) * address.local_position + 1;
      address.datapage_index += powers_[max_depth_ - address.level] * address.local_position;
    }
    return address.datapage_index;
  }

  void UpdatePageFreeSpace(uint32_t page_number, uint32_t free_space) override {
    FsmAddress address={.level=1, .local_position=0, .fsm_index=0, .datapage_index=0};
    std::vector<std::shared_ptr<IFrame>> frames;
    std::vector<FsmAddress> addresses;
    for (; address.level <= max_depth_; address.level++) {
      auto frame = frame_manager_->GetFrame(address.fsm_index);
      frames.push_back(frame);
      address.local_position = page_number / powers_[max_depth_ - address.level] % slots_per_page_;
      addresses.push_back(address);
      address.fsm_index += (powers_[max_depth_ - address.level] - 1) / (slots_per_page_ - 1) * address.local_position + 1;
      address.datapage_index += powers_[max_depth_ - address.level] * address.local_position;
    }
    uint8_t new_element = free_space / quantization_;
    for (uint32_t level = max_depth_; level >= 1; level--) {
      frames[level - 1]->Data()[addresses[level - 1].local_position] = new_element;
      frames[level - 1]->MarkDirty();
      new_element = GetMaxElement(frames[level - 1]);
    }
  }

  void AppendPage() override {
    FsmAddress address={.level=1, .local_position=0, .fsm_index=0, .datapage_index=0};
    uint64_t page_number = n_datapages_;
    for (; address.level <= max_depth_; address.level++) {
      if (address.datapage_index >= n_datapages_) {
        frame_manager_->AppendFrame();
      }
      address.local_position = page_number / powers_[max_depth_ - address.level] % slots_per_page_;
      address.fsm_index += (powers_[max_depth_ - address.level] - 1) / (slots_per_page_ - 1) * address.local_position + 1;
      address.datapage_index += powers_[max_depth_ - address.level] * address.local_position;
    }
    n_datapages_++;
    UpdateHeadNoeNDataPages();
  }

  void RemovePage() override {
    FsmAddress address={.level=1, .local_position=0, .fsm_index=0, .datapage_index=0};
    uint64_t page_number = n_datapages_ - 1;
    std::vector<uint64_t> local_positions;
    for (; address.level <= max_depth_; address.level++) {
      address.local_position = page_number / powers_[max_depth_ - address.level] % slots_per_page_;
      address.fsm_index += (powers_[max_depth_ - address.level] - 1) / (slots_per_page_ - 1) * address.local_position + 1;
      address.datapage_index += powers_[max_depth_ - address.level] * address.local_position;
      local_positions.push_back(address.local_position);
    }
    for (int32_t i = local_positions.size() - 1; i >= 0 && local_positions[i] == 0; i--) {
      frame_manager_->DeleteLastFrame();
    }
    n_datapages_--;
    if (n_datapages_ > 0) {
      UpdateHeadNoeNDataPages();
    }
  }

  uint64_t LogicalToPhysical(FsmAddress id) const {
    uint64_t left_leaf_position = id.local_position;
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
    return FsmAddress{.level = node.level - 1u, .local_position = node.local_position * slots_per_page_ + slot};
  }

  FsmAddress GetParent(FsmAddress node) const {
    return FsmAddress{.level = node.level + 1, .local_position = node.local_position / slots_per_page_};
  }

 private:
  uint8_t GetMaxElement(std::shared_ptr<IFrame> frame) {
    uint8_t max_element = 0;
    for (uint64_t i = 0; i < slots_per_page_; i++) {
      max_element = std::max(max_element, frame->Data()[i]);
    }
    return max_element;
  }

  uint32_t DiffHeadNode(uint32_t level) const {
    if (level == 1) {
      return sizeof(uint64_t);
    }
    return 0;
  }

  void UpdateHeadNoeNDataPages() {
    auto head_frame = frame_manager_->GetFrame(0);
    std::memcpy(head_frame->Data() + page_size_ - sizeof(uint64_t), &n_datapages_, sizeof(uint64_t));
    head_frame->MarkDirty();
  }

  uint8_t OriginalToQuantized(uint32_t space) const { return space * 256 / page_size_; }

  std::shared_ptr<IFsmFrameManager> frame_manager_;
  uint32_t page_size_;
  uint64_t n_datapages_;
  uint64_t slots_per_page_;
  uint32_t max_depth_;
  uint32_t quantization_;
  std::vector<uint64_t> powers_;
};

}  // namespace

std::shared_ptr<IFreeSpaceMap> MakeFreeSpaceMap(std::shared_ptr<IFsmFrameManager> frame_manager, uint64_t page_size,
                                                uint64_t max_depth) {
  return std::make_shared<FreeSpaceMap>(frame_manager, static_cast<uint32_t>(page_size), max_depth);
}

}  // namespace db
