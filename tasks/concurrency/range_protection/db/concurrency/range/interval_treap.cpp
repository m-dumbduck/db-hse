#include "db/concurrency/range/interval_treap.h"

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace db::concurrency {






std::pair<IntervalTreap::NodePtr, IntervalTreap::NodePtr> IntervalTreap::Split(NodePtr root, const Node& splitter) {
  if (!root) {
    return {nullptr, nullptr};
  }

  if (root->Order() < splitter.Order()) {
    auto [left, right] = Split(root->right, splitter);
    root->right = left;
    Recalc(*root);
    return {root, right};
  }

  auto [left, right] = Split(root->left, splitter);
  root->left = right;
  Recalc(*root);
  return {std::move(left), std::move(root)};
}

IntervalTreap::NodePtr IntervalTreap::Merge(NodePtr left, NodePtr right) {
  if (!left) {
    return right;
  }
  if (!right) {
    return left;
  }

  if (left->priority >= right->priority) {
    left->right = Merge(left->right, right);
    Recalc(*left);
    return left;
  }

  right->left = Merge(left, right->left);
  Recalc(*right);
  return right;
}

void IntervalTreap::Recalc(Node& node) {
  node.node_with_max_end = &node;

  if (node.left) {
    auto left_max = node.left->node_with_max_end;
    if (node.node_with_max_end->range.right < left_max->range.right) {
      node.node_with_max_end = left_max;
    }
  }

  if (node.right) {
    auto right_max = node.right->node_with_max_end;
    if (node.node_with_max_end->range.right < right_max->range.right) {
      node.node_with_max_end = right_max;
    }
  }
}

void IntervalTreap::Insert(const OwnerId& owner_id, Range range) {
  auto node = std::make_shared<Node>(range, owner_id, rnd_());
  if (ranges_[owner_id].find({node->range.left, node->range.right}) != ranges_[owner_id].end()) {
    return;
  }
  ranges_[owner_id][{node->range.left, node->range.right}] = node;
  auto [left, right] = Split(root_, *node);
  root_ = Merge(left, Merge(node, right));
  size_++;
}

void IntervalTreap::Erase(NodePtr& root, const NodePtr& target) {
  if (!root) {
    return;
  }

  if (root.get() == target.get()) {
    root = Merge(root->left, root->right);
    return;
  }

  if (target->Order() < root->Order()) {
    Erase(root->left, target);
  } else {
    Erase(root->right, target);
  }
  Recalc(*root);
}

void IntervalTreap::EraseAll(const OwnerId& owner_id) {
  auto owner = ranges_.find(owner_id);
  if (owner == ranges_.end()) {
    return;
  }

  for (const auto& [range, node] : owner->second) {
    Erase(root_, node);
    size_--;
  }
  ranges_.erase(owner);
}


void IntervalTreap::FindInSubtree(NodePtr node, const Key& key, const OwnerId& excluded_owner, std::vector<OwnerId>& result) const {
  if (!node || node->node_with_max_end->range.right <= key) {
    return;
  }

  FindInSubtree(node->left, key, excluded_owner, result);
  if (key < node->range.left) {
    return;
  }

  if (key < node->range.right && node->owner_id != excluded_owner) {
    result.push_back(node->owner_id);
  }
  FindInSubtree(node->right, key, excluded_owner, result);
}

std::vector<IntervalTreap::OwnerId> IntervalTreap::Find(const Key& key, const OwnerId& excluded_owner) const {
  std::vector<OwnerId> result;
  FindInSubtree(root_, key, excluded_owner, result);
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
}

uint64_t IntervalTreap::Size() const {
  return size_;
}








}  // namespace db::concurrency
