#pragma once

#include <memory>

#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"

namespace db {

class IBufferPool : public IFrameProvider {
 public:
  virtual std::shared_ptr<IFrame> GetFrame(FrameId id) = 0;
};

std::shared_ptr<IBufferPool> MakeBufferPool(std::shared_ptr<IFrameProvider> frame_provider, uint64_t entries_limit);

}  // namespace db
