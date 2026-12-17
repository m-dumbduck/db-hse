#include "db/concurrency/range/range_protection.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "db/common/macro.h"
#include "db/concurrency/range/interval_treap.h"

namespace db::concurrency {

RangeProtection::RangeProtection() { THROW_NOT_IMPLEMENTED; }

RangeProtection::~RangeProtection() = default;

RangeProtection::RangeProtection(RangeProtection&&) noexcept = default;

RangeProtection& RangeProtection::operator=(RangeProtection&&) noexcept = default;

void RangeProtection::Protect(const TransactionId& transaction_id, Range range) { THROW_NOT_IMPLEMENTED; }

std::vector<RangeProtection::TransactionId> RangeProtection::FindAffectedTransactions(
    const Key& key, const TransactionId& writer_id) const {
  THROW_NOT_IMPLEMENTED;
}

void RangeProtection::ReleaseTransaction(const TransactionId& transaction_id) { THROW_NOT_IMPLEMENTED; }

size_t RangeProtection::Size() const { THROW_NOT_IMPLEMENTED; }

}  // namespace db::concurrency
