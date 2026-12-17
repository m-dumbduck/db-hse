#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <queue>
#include <vector>

#include "db/common/macro.h"
#include "db/common/stream.h"

namespace db {

// K-way merger that merges multiple sorted streams into one sorted stream
// using a min-heap (priority queue).
//
// Template parameters:
//   T: element type
//   Compare: comparison function (default: std::less<T> for ascending order)
//
// Algorithm:
//   1. Initialize heap with first element from each stream
//   2. Extract minimum element from heap
//   3. Advance the stream that produced the minimum
//   4. Insert next element from that stream into heap
//   5. Repeat until all streams are exhausted
//
// Complexity:
//   Time: O(N log K), where N = total elements, K = number of streams
//   Space: O(K) for the heap
//
// Example:
//   auto s1 = MakeStream({1, 3, 5});
//   auto s2 = MakeStream({2, 4, 6});
//   auto merger = MakeMerger<int>({s1, s2});
//   while (auto val = merger->Next()) {
//     // Process *val (produces: 1, 2, 3, 4, 5, 6)
//   }
template <typename T, typename Compare = std::less<T>>
class IMerger : public IStream<T> {
 public:
  // Returns next element in sorted order, or nullopt if all streams exhausted
  std::optional<T> Next() override = 0;

  virtual ~IMerger() = default;
};

namespace internal {

// Implementation of K-way merger
template <typename T, typename Compare>
class KWayMerger final : public IMerger<T, Compare> {
 public:
  explicit KWayMerger(std::vector<std::shared_ptr<IStream<T>>> sources, Compare comp)
      : sources_(std::move(sources)), comp_(comp), heap_(ItemCompare(comp_)) {
    for (uint64_t i = 0; i < sources_.size(); i++) {
      std::optional<T> elem = sources_[i]->Next();
      if (elem) {
        heap_.push({std::move(elem.value()), i});
      }
    }
  }

  std::optional<T> Next() override {
    if (heap_.empty()) {
      return std::nullopt;
    }
    Item item = std::move(heap_.top());
    heap_.pop();
    std::optional<T> new_elem = sources_[item.source]->Next();
    if (new_elem) {
      heap_.push({std::move(new_elem.value()), item.source});
    }
    return std::move(item.value);
  }

 private:
  struct Item {
    T value;
    uint64_t source;
  };

  struct ItemCompare {
    Compare comp;
    bool operator()(const Item& a, const Item& b) const {
      return comp(b.value, a.value);
    }
  };

  std::vector<std::shared_ptr<IStream<T>>> sources_;
  Compare comp_;
  std::priority_queue<Item, std::vector<Item>, ItemCompare> heap_;
};

}  // namespace internal

// Factory function to create a K-way merger
//
// Parameters:
//   sources: vector of sorted streams to merge (each must be sorted according to comp)
//   comp: comparison function for ordering (default: std::less<T>)
//
// Returns:
//   Shared pointer to merger stream that produces elements in sorted order
template <typename T, typename Compare = std::less<T>>
std::shared_ptr<IMerger<T, Compare>> MakeMerger(std::vector<std::shared_ptr<IStream<T>>> sources,
                                                Compare comp = Compare()) {
  return std::make_shared<internal::KWayMerger<T, Compare>>(std::move(sources), comp);
}

}  // namespace db
