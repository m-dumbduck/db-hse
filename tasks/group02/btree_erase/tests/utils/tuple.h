#pragma once

#include "db/types/tuple.h"

namespace db {

inline Tuple ExtractKeyColumns(const Tuple& input, uint64_t key_columns_count) {
  std::vector<Datum> result_values;
  Bitmask result_bitmask(key_columns_count);

  uint64_t value_index = 0;
  for (uint64_t i = 0; i < key_columns_count; ++i) {
    result_bitmask.Set(i, input.is_null.Get(i));
    if (!input.is_null.Get(i)) {
      result_values.emplace_back(input.values[value_index++]);
    }
  }

  return Tuple{.values = std::move(result_values), .is_null = std::move(result_bitmask)};
}

}  // namespace db
