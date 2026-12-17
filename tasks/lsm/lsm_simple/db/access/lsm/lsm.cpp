#include "db/access/lsm/lsm.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include "db/access/lsm/compaction.h"
#include "db/access/lsm/memtable.h"
#include "db/access/lsm/sstable.h"
#include "db/common/macro.h"
#include "db/execution/merge.h"
#include "db/storage/memory_file.h"

namespace db::lsm {

std::unique_ptr<ILSM> MakeLsm(const LsmOptions& options, std::shared_ptr<ILevelsProvider> levels_provider,
                              std::shared_ptr<ISSTableSerializer> sstable_factory) {
  THROW_NOT_IMPLEMENTED;
}

std::unique_ptr<ILSM> MakeGranularLsm(const GranularLsmOptions& options,
                                      std::shared_ptr<ILevelsProvider> levels_provider,
                                      std::shared_ptr<ISSTableSerializer> sstable_factory) {
  THROW_NOT_IMPLEMENTED;
}

}  // namespace db::lsm
