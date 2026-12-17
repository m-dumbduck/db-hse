#pragma once

#include <compare>
#include <memory>
#include <vector>

#include "db/types/datum.h"
#include "db/types/tuple.h"

namespace db {

class IDatumComparator {
 public:
  // Compares two Datum values and returns their ordering.
  // Both datums must be of the type supported by this comparator.
  virtual std::strong_ordering Compare(const Datum& lhs, const Datum& rhs) const = 0;

  // Indicates whether NULL values should be ordered before non-NULL values.
  virtual bool AreNullsFirst() const = 0;

  virtual ~IDatumComparator() = default;
};

class INegativeComparator : public IDatumComparator {
 public:
  INegativeComparator(std::shared_ptr<IDatumComparator> comparator) : comparator_(comparator) {}

  std::strong_ordering Compare(const Datum& lhs, const Datum& rhs) const override {
    return comparator_->Compare(rhs, lhs);
  }

  bool AreNullsFirst() const override { return !comparator_->AreNullsFirst(); }

 private:
  std::shared_ptr<IDatumComparator> comparator_;
};

class Int64Comparator : public IDatumComparator {
 public:
  Int64Comparator(bool are_nulls_first = true) : are_nulls_first_(are_nulls_first) {}

  std::strong_ordering Compare(const Datum& lhs, const Datum& rhs) const override {
    int64_t lhs_val = DatumLoadInt64(lhs);
    int64_t rhs_val = DatumLoadInt64(rhs);
    return lhs_val <=> rhs_val;
  }

  bool AreNullsFirst() const override { return are_nulls_first_; }

 private:
  bool are_nulls_first_;
};

class StringComparator : public IDatumComparator {
 public:
  StringComparator(bool are_nulls_first = true) : are_nulls_first_(are_nulls_first) {}

  std::strong_ordering Compare(const Datum& lhs, const Datum& rhs) const override {
    std::string lhs_str = DatumLoadString(lhs);
    std::string rhs_str = DatumLoadString(rhs);
    return lhs_str <=> rhs_str;
  }

  bool AreNullsFirst() const override { return are_nulls_first_; }

 private:
  bool are_nulls_first_;
};

// Comparator for tuples that compares them attribute-by-attribute.
// Each attribute is compared using its corresponding IDatumComparator.
// Comparison proceeds left-to-right, stopping at the first non-equal attribute.
//
// IMPORTANT: The comparator only uses the first N attributes, where N is the number
// of comparators provided. This allows comparing tuples by a key prefix.
//
// Example:
//   If comparators.size() == 2, only the first 2 attributes are compared,
//   even if the tuple has more attributes
class TupleComparator {
 public:
  TupleComparator(std::vector<std::shared_ptr<IDatumComparator>> comparators) : comparators_(std::move(comparators)) {}

  std::strong_ordering Compare(const Tuple& lhs, const Tuple& rhs) const {
    uint32_t current_datum_lhs = 0;
    uint32_t current_datum_rhs = 0;
    for (uint32_t i = 0; i < comparators_.size(); ++i) {
      if (lhs.is_null.Get(i) && rhs.is_null.Get(i)) {
        continue;
      }
      if (lhs.is_null.Get(i)) {
        return comparators_[i]->AreNullsFirst() ? std::strong_ordering::less : std::strong_ordering::greater;
      }
      if (rhs.is_null.Get(i)) {
        return comparators_[i]->AreNullsFirst() ? std::strong_ordering::greater : std::strong_ordering::less;
      }
      const auto& lhs_datum = lhs.values[current_datum_lhs++];
      const auto& rhs_datum = rhs.values[current_datum_rhs++];

      std::strong_ordering result = comparators_[i]->Compare(lhs_datum, rhs_datum);
      if (result != std::strong_ordering::equal) {
        return result;
      }
    }

    return std::strong_ordering::equal;
  }

  const std::vector<std::shared_ptr<IDatumComparator>>& GetComparators() const { return comparators_; }

 private:
  std::vector<std::shared_ptr<IDatumComparator>> comparators_;
};

}  // namespace db
