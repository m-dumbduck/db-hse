#include "db/access/lsm/compaction.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include "db/common/macro.h"
#include "db/execution/merge.h"
#include "db/storage/memory_file.h"

namespace db::lsm {

std::unique_ptr<ICompactionPicker> MakeLevelCompactionPicker(const LsmOptions& options) { THROW_NOT_IMPLEMENTED; }

std::unique_ptr<ICompactionPicker> MakeGranularCompactionPicker(const LsmOptions& options) { THROW_NOT_IMPLEMENTED; }

Compactor::Compactor(std::shared_ptr<ISSTableSerializer> serializer, uint64_t max_sstable_size)
    : serializer_(std::move(serializer)), max_sstable_size_(max_sstable_size) {
  THROW_NOT_IMPLEMENTED;
}

CompactionResult Compactor::Run(const CompactionPlan& plan, const GcContext& gc) const { THROW_NOT_IMPLEMENTED; }

}  // namespace db::lsm
