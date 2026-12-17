#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "db/access/columnar/compressor.h"

namespace db {

struct RecursiveCompressionOptions {
  size_t sample_count = 10;
  size_t sample_length = 64;
  uint32_t seed = 2101;
  unsigned max_depth = 3;
};

struct CompressionSampleRange {
  size_t offset;
  size_t count;
  bool operator==(const CompressionSampleRange&) const = default;
};

std::vector<CompressionSampleRange> MakeCompressionSampleRanges(size_t size,
                                                                const RecursiveCompressionOptions& options);

std::shared_ptr<ICompressor> MakeRecursiveCompressor(RecursiveCompressionOptions options = {});

}  // namespace db
