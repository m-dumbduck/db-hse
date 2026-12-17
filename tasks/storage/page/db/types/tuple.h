#pragma once

#include <cstddef>
#include <vector>

#include "db/types/bitmask.h"
#include "db/types/datum.h"

namespace db {

struct Tuple {
  // contains only non-null values
  // if you want to get the n-th attribute, you must first calculate its position in the array of values
  std::vector<Datum> values;
  Bitmask is_null;

  bool operator==(const Tuple& other) const = default;
};

inline bool IsNull(const Tuple& tuple, size_t column) { return tuple.is_null.Get(column); }

// Precondition: the requested logical column is not NULL.
inline const Datum& GetDatum(const Tuple& tuple, size_t column) {
  size_t value_index = 0;
  for (size_t i = 0; i < column; ++i) {
    if (!IsNull(tuple, i)) {
      ++value_index;
    }
  }
  return tuple.values.at(value_index);
}

inline Tuple ProjectTuple(const Tuple& tuple, const std::vector<size_t>& columns) {
  Tuple result{.values = {}, .is_null = Bitmask(columns.size())};
  result.values.reserve(columns.size());
  for (size_t output_column = 0; output_column < columns.size(); ++output_column) {
    size_t input_column = columns[output_column];
    if (IsNull(tuple, input_column)) {
      result.is_null.Set(output_column, true);
    } else {
      result.values.push_back(GetDatum(tuple, input_column));
    }
  }
  return result;
}

}  // namespace db
