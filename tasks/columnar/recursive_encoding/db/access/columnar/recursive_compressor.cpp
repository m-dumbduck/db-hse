#include "db/access/columnar/recursive_compressor.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/access/columnar/encoding.h"
#include "db/common/macro.h"

namespace db {

std::vector<CompressionSampleRange> MakeCompressionSampleRanges(size_t size,
                                                                const RecursiveCompressionOptions& options) {
  THROW_NOT_IMPLEMENTED;
}

std::shared_ptr<ICompressor> MakeRecursiveCompressor(RecursiveCompressionOptions options) { THROW_NOT_IMPLEMENTED; }

}  // namespace db
