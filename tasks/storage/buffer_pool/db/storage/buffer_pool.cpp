#include "db/storage/buffer_pool.h"

#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <list>

#include "db/common/macro.h"
#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"

namespace db {

namespace {

uint64_t FrameIdToUInt(FrameId id) {
  return (static_cast<uint64_t>(id.page_id) << 16) + id.table_id;
}

class BufferPool : public IBufferPool {
 public:
  BufferPool(std::shared_ptr<IFrameProvider> frame_provider, uint64_t entries_limit) 
    : frame_provider_(frame_provider), entries_limit_(entries_limit) {
  }

  std::shared_ptr<IFrame> GetFrame(FrameId id) {
    uint64_t key = FrameIdToUInt(id);
    if (map_.find(key) != map_.end()) {
      if (map_[key].first.first == 0) {
        cache_hot_.splice(cache_hot_.begin(), cache_cold_, map_[key].first.second);
      } else {
        cache_hot_.splice(cache_hot_.begin(), cache_hot_, map_[key].first.second);
      }
      map_[key].first.first = 1;
      return map_[key].second;
    }
    if (cache_cold_.size() + cache_hot_.size() == entries_limit_) {
      if (!EraseFromCache(&cache_cold_)) {
        EraseFromCache(&cache_hot_);
      }
    }
    std::shared_ptr<IFrame> new_frame = frame_provider_->GetFrame(id);
    if (cache_cold_.size() + cache_hot_.size() == entries_limit_ || !new_frame) {
      return new_frame;
    }
    cache_cold_.push_front(key);
    map_[key] = {{0, cache_cold_.begin()}, new_frame};
    return map_[key].second;
    
  }
  void Invalidate(FrameId id) {
    uint64_t key = FrameIdToUInt(id);
    if (map_.find(key) == map_.end()) {
      return;
    }
    if (map_[key].second.use_count() > 1) {
      throw std::runtime_error("frame is still in use");
    }
    if (map_[key].first.first == 0) {
      cache_cold_.erase(map_[key].first.second);
    } else {
      cache_hot_.erase(map_[key].first.second);
    }
    
    map_.erase(key);
  }
 private:
  std::shared_ptr<IFrameProvider> frame_provider_;
  uint64_t entries_limit_;
  std::list<uint64_t> cache_hot_;
  std::list<uint64_t> cache_cold_;
  std::unordered_map<uint64_t, std::pair<std::pair<uint32_t, std::list<uint64_t>::iterator>, std::shared_ptr<IFrame>>> map_;

  bool EraseFromCache(std::list<uint64_t>* cache) {
    for (auto it = cache->rbegin(); it != cache->rend(); it++) {
      uint64_t key_to_purge = *it;
      if (map_[key_to_purge].second.use_count() == 1) {
        cache->erase(map_[key_to_purge].first.second);
        map_.erase(key_to_purge);
        return true;
      }
    }
    return false;
  }
};


}  // namespace

std::shared_ptr<IBufferPool> MakeBufferPool(std::shared_ptr<IFrameProvider> frame_provider, uint64_t entries_limit) {
  return std::make_shared<BufferPool>(frame_provider, entries_limit);
}

}  // namespace db
