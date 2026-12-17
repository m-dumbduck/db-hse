#include "db/concurrency/range/range_protection.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "db/common/macro.h"
#include "db/concurrency/range/interval_treap.h"

namespace db::concurrency {

RangeProtection::RangeProtection() {
  tree_ = std::make_unique<IntervalTreap>();
}

RangeProtection::~RangeProtection() = default;

RangeProtection::RangeProtection(RangeProtection&&) noexcept = default;

RangeProtection& RangeProtection::operator=(RangeProtection&&) noexcept = default;

void RangeProtection::Protect(const TransactionId& transaction_id, Range range) {
  tree_->Insert(transaction_id, range);
}

std::vector<RangeProtection::TransactionId> RangeProtection::FindAffectedTransactions(
    const Key& key, const TransactionId& writer_id) const {
  return tree_->Find(key, writer_id);
}

void RangeProtection::ReleaseTransaction(const TransactionId& transaction_id) {
  tree_->EraseAll(transaction_id);
}

size_t RangeProtection::Size() const {
  return tree_->Size();
}

}  // namespace db::concurrency
