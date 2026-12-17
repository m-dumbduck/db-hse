#include "db/storage/buffer_pool.h"

#include <stdexcept>
#include <unordered_map>
#include <vector>

#include "db/common/macro.h"
#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"

namespace db {

namespace {}  // namespace

std::shared_ptr<IBufferPool> MakeBufferPool(std::shared_ptr<IFrameProvider> frame_provider, uint64_t entries_limit) {
  THROW_NOT_IMPLEMENTED;
}

}  // namespace db
