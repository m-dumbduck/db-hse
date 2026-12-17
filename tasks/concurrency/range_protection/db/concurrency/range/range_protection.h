#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace db::concurrency {

class IntervalTreap;

class RangeProtection {
 public:
  using Key = std::vector<uint8_t>;
  using TransactionId = std::vector<uint8_t>;

  struct Range {
    Key left;
    Key right;
  };

  RangeProtection();
  ~RangeProtection();

  RangeProtection(const RangeProtection&) = delete;
  RangeProtection& operator=(const RangeProtection&) = delete;
  RangeProtection(RangeProtection&&) noexcept;
  RangeProtection& operator=(RangeProtection&&) noexcept;

  void Protect(const TransactionId& transaction_id, Range range);

  std::vector<TransactionId> FindAffectedTransactions(const Key& key, const TransactionId& writer_id) const;

  void ReleaseTransaction(const TransactionId& transaction_id);

  size_t Size() const;

 private:
  std::unique_ptr<IntervalTreap> tree_;
};

}  // namespace db::concurrency
