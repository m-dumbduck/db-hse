#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <vector>

#include "db/concurrency/range/range_protection.h"

namespace db::concurrency {


class IntervalTreap {
 public:
  using Key = RangeProtection::Key;
  using OwnerId = RangeProtection::TransactionId;
  using Range = RangeProtection::Range;

  void Insert(const OwnerId& owner_id, Range range);
  std::vector<OwnerId> Find(const Key& key, const OwnerId& excluded_owner) const;
  void EraseAll(const OwnerId& owner_id);
  uint64_t Size() const;

 private:
  struct Node {
    Node(Range interval, const OwnerId& id, uint32_t priority) : range(std::move(interval)), owner_id(id), priority(priority), node_with_max_end(this) {
    }

    auto Order() const {
      return std::tie(range.left, range.right, owner_id);
    }

    Range range;
    OwnerId owner_id;
    uint32_t priority;
    const Node* node_with_max_end;
    std::shared_ptr<Node> left;
    std::shared_ptr<Node> right;
  };

  using NodePtr = std::shared_ptr<Node>;

  void Recalc(Node& node);
  std::pair<NodePtr, NodePtr> Split(NodePtr root, const Node& splitter);
  NodePtr Merge(NodePtr left, NodePtr right);
  void Erase(NodePtr& root, const NodePtr& target);
  void FindInSubtree(NodePtr node, const Key& key, const OwnerId& excluded_owner, std::vector<OwnerId>& result) const;

  NodePtr root_;
  std::map<OwnerId, std::map<std::pair<Key, Key>, NodePtr>> ranges_;
  std::mt19937 rnd_;
  uint64_t size_ = 0;
};



}  // namespace db::concurrency
