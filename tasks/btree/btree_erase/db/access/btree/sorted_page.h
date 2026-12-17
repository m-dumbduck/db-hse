#pragma once

#include <memory>

#include "db/common/comparator.h"
#include "db/storage/frame.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db {

// Interface for a sorted page that stores tuples in sorted order.
// Tuples are kept sorted according to the provided comparator.
// Each tuple is assigned a tuple ID (uint16_t) based on its position in sorted order.
//
// IMPORTANT: Tuple IDs CAN CHANGE after insertions and deletions.
// - When a tuple is deleted, all tuples with higher IDs are shifted down by 1.
// - When a tuple is inserted, tuples at the insertion position and after are shifted up by 1.
// - Tuple IDs represent positions: valid IDs are always in range [0, TupleCount()).
// - Do NOT cache tuple IDs across operations - they may become invalid or point to different tuples.
class ISortedPage {
 public:
  virtual uint16_t LowerBound(const Tuple& tuple) = 0;

  virtual uint16_t UpperBound(const Tuple& tuple) = 0;

  // Inserts a tuple and returns its ID. Precondition: enough free space.
  virtual uint16_t AppendTuple(const Tuple& tuple) = 0;

  // Deletes a tuple by ID. The freed space becomes available.
  virtual void DeleteTuple(uint16_t tuple_id) = 0;

  // Loads a tuple by ID. Precondition: tuple_id in range [0, TupleCount()).
  virtual Tuple LoadTuple(uint16_t tuple_id) = 0;

  // Returns the number of tuples in the page.
  virtual uint16_t TupleCount() = 0;

  // Returns the amount of free space in bytes.
  virtual uint16_t FreeSpace() = 0;

  // Merges all tuples from 'other' into this page in sorted order.
  // After merge, this page contains all tuples; state of 'other' is unspecified.
  // Precondition: enough free space for all tuples from both pages.
  virtual void Merge(std::shared_ptr<ISortedPage> other) = 0;

  // Splits this page into two pages, distributing tuples approximately in half.
  // For equal-sized tuples: must split at mid_point = TupleCount() / 2.
  // For varying sizes: may split by tuple count or by occupied space (both acceptable).
  // Returns a new ISortedPage on 'new_frame' containing the second half.
  virtual std::shared_ptr<ISortedPage> Split(std::shared_ptr<IFrame> new_frame) = 0;

  virtual ~ISortedPage() = default;
};

// Creates a sorted page instance on the given frame.
// If the frame is new, initializes a new page; if it contains data, loads existing page.
std::shared_ptr<ISortedPage> MakeSortedPage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema,
                                            std::shared_ptr<TupleComparator> comparator);

}  // namespace db
