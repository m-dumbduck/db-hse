#pragma once

#include <cstdint>
#include <vector>

#include "db/access/columnar/column.h"

namespace db {

// Generic compression interface for columnar int64 data.
// CompressedData is a flexible container supporting various compression schemes:
// - byte_columns: byte arrays (e.g., bit-packed data)
// - int64_columns: auxiliary int64 arrays (e.g., dictionaries, deltas)
// - int64_values: standalone int64 metadata (e.g., min/first value)
// - compression_metadata: encoding identifiers and parameters
// Implementations choose which fields to populate based on the encoding strategy.
class ICompressor {
 public:
  struct CompressedData {
    std::vector<U8Column> byte_columns;
    std::vector<I64Column> int64_columns;
    std::vector<int64_t> int64_values;
    std::vector<uint8_t> compression_metadata;
  };

  virtual CompressedData Compress(const I64Column& column) const = 0;
  virtual I64Column Decompress(const CompressedData& compressed_data) const = 0;

  virtual ~ICompressor() = default;
};

}  // namespace db
