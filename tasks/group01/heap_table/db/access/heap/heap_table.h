#pragma once

#include "db/access/heap/free_space_map.h"
#include "db/access/table.h"
#include "db/storage/file.h"
#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"
#include "db/storage/page.h"
#include "db/types/types.h"

namespace db {

class ITableFrameManager {
 public:
  virtual uint64_t FrameCount() const = 0;

  virtual uint64_t AppendFrame() = 0;
  virtual void DeleteLastFrame() = 0;

  virtual std::shared_ptr<IFrame> GetFrame(uint64_t) = 0;

  virtual ~ITableFrameManager() = default;
};

std::shared_ptr<ITableFrameManager> MakeTableFrameManager(std::shared_ptr<SlicedFile> slicer,
                                                          std::shared_ptr<IFrameProvider> pool, uint16_t table_id);

std::shared_ptr<ITable> MakeTable(std::shared_ptr<ITableFrameManager> frame_manager,
                                  std::shared_ptr<const Schema> schema, std::shared_ptr<IFreeSpaceMap> free_space_map);

}  // namespace db
