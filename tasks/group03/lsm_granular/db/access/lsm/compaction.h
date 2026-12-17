#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "db/access/lsm/lsm.h"

namespace db::lsm {

struct CompactionInput {
  size_t level;
  size_t index;
  std::shared_ptr<const IFile> file;
  SSTableMetadata metadata;
};

// Valid for the level layout observed by Pick; apply before changing that layout.
// Inputs are unique and sorted by (level, index), with at least one source file.
// All destination files overlapping the source range must be included.
struct CompactionPlan {
  std::vector<CompactionInput> inputs;
  size_t target_level = 0;
  // Position in the target level after removing the inputs.
  size_t insert_position = 0;
  // The target is the bottommost nonempty level, or a new level below it.
  bool drop_tombstones = false;
};

class ICompactionPicker {
 public:
  // Choose one operation, without modifying levels or reading table contents.
  virtual std::optional<CompactionPlan> Pick(const ILevelsProvider& levels) = 0;
  virtual ~ICompactionPicker() = default;
};

std::unique_ptr<ICompactionPicker> MakeLevelCompactionPicker(const LsmOptions& options);
std::unique_ptr<ICompactionPicker> MakeGranularCompactionPicker(const LsmOptions& options);

struct GcContext {
  // Minimum active history boundary, or the current sequence number if none are pinned.
  uint64_t oldest_sequence_number;
};

struct CompactionOutput {
  std::shared_ptr<const IFile> file;
  SSTableMetadata metadata;
};

struct CompactionResult {
  std::vector<CompactionOutput> outputs;
};

// Executes a supplied plan. Does not modify levels or pick further work.
class Compactor {
 public:
  Compactor(std::shared_ptr<ISSTableSerializer> serializer, uint64_t max_sstable_size);
  CompactionResult Run(const CompactionPlan& plan, const GcContext& gc) const;

 private:
  std::shared_ptr<ISSTableSerializer> serializer_;
  uint64_t max_sstable_size_;
};

}  // namespace db::lsm
