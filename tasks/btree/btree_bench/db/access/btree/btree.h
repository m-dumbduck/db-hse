#pragma once

#include <memory>
#include <optional>

#include "db/common/comparator.h"
#include "db/common/stream.h"
#include "db/storage/frame.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db {

// B-Tree interface for managing sorted tuples.
//
// Key and Value Columns:
// - Each tuple consists of key columns and optional value columns (all stored in one Tuple object)
// - The TupleComparator defines which columns are keys (first N columns matched by comparator count)
// - Example: Schema(int64, string, int64) with comparator on first 2 columns:
//   * Key columns: [0, 1] (int64, string)
//   * Value column: [2] (int64)
// - Comparison and lookup operations use only the key columns
// - The tree stores full tuples (key + value) in leaf nodes
//
// The tree stores full tuples in leaf nodes and uses key prefixes in internal nodes.
class IBTree {
 public:
  // Inserts a tuple into the B-Tree.
  // The tuple must be a full tuple matching the schema (key + value columns).
  // If a tuple with the same key already exists, behavior is undefined (implementation-specific).
  virtual void Insert(Tuple tuple) = 0;

  // Removes a tuple from the B-Tree by its key.
  // The 'tuple' parameter should contain at least the key columns.
  // Returns true if found and removed, false otherwise.
  // After removal, empty pages are deleted and adjacent pages with low fill factor are merged.
  virtual bool Remove(Tuple tuple) = 0;

  // Finds the smallest tuple with key strictly greater than the given tuple's key.
  // Returns the full stored tuple, or std::nullopt if none exists.
  virtual std::optional<Tuple> FindGreater(Tuple tuple) = 0;

  // Finds a tuple with key equal to the given tuple's key.
  // Returns the full stored tuple, or std::nullopt if none exists.
  virtual std::optional<Tuple> FindEqual(Tuple tuple) = 0;

  // Finds the largest tuple with key strictly less than the given tuple's key.
  // Returns the full stored tuple, or std::nullopt if none exists.
  virtual std::optional<Tuple> FindLess(Tuple tuple) = 0;

  // Returns the tuple with maximum key, or std::nullopt if the tree is empty.
  virtual std::optional<Tuple> Max() = 0;

  // Returns the tuple with minimum key, or std::nullopt if the tree is empty.
  virtual std::optional<Tuple> Min() = 0;

  // Creates a stream for forward (ascending) iteration through the tree.
  // If first_tuple is provided, starts from the smallest tuple with key >= first_tuple's key.
  // If first_tuple is std::nullopt, starts from the minimum tuple.
  virtual std::shared_ptr<IStream<Tuple>> MakeForwardScan(std::optional<Tuple> first_tuple) = 0;

  // Creates a stream for backward (descending) iteration through the tree.
  // If first_tuple is provided, starts from the largest tuple with key <= first_tuple's key.
  // If first_tuple is std::nullopt, starts from the maximum tuple.
  virtual std::shared_ptr<IStream<Tuple>> MakeBackwardScan(std::optional<Tuple> first_tuple) = 0;

  virtual void Clear() = 0;

  virtual ~IBTree() = default;
};

// Frame manager interface for B-Tree page allocation and access.
class IBTreeFrameManager {
 public:
  // Allocates a new frame and returns its ID.
  virtual uint64_t CreateFrame() = 0;

  // Deletes a frame and releases its resources.
  // After deletion, GetFrame(frame_id) should return nullptr.
  virtual void DeleteFrame(uint64_t frame_id) = 0;

  // Retrieves a frame by ID. Returns nullptr if the frame doesn't exist or was deleted.
  // Frame data persists across multiple GetFrame calls with the same ID (until DeleteFrame).
  virtual std::shared_ptr<IFrame> GetFrame(uint64_t frame_id) = 0;

  virtual ~IBTreeFrameManager() = default;
};

// Creates a B-Tree instance.
// The first call initializes a metadata page at frame ID 0 storing the root page ID.
// If frame 0 already exists, loads the existing tree.
std::shared_ptr<IBTree> MakeBTree(std::shared_ptr<IBTreeFrameManager> frame_provider,
                                  std::shared_ptr<const Schema> schema, std::shared_ptr<TupleComparator> comparator);

}  // namespace db
