#include "db/access/columnar/adaptive_compressor.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/access/columnar/encoding.h"
#include "db/common/macro.h"

namespace db {

namespace {

enum Encoding : uint8_t {
  kRunLength = 0,
  kDictionary = 1,
  kFrameOfReference = 2,
  kDelta = 3,
  kBitPacking = 4,
};


class AdaptiveCompressor : public ICompressor {
 public:
  CompressedData Compress(const I64Column& column) const override {
    std::vector<uint64_t> sizes = {
        EstimateRunLength(column),
        EstimateDictionary(column),
        EstimateFrameOfReference(column),
        EstimateDelta(column),
        EstimateBitPacking(column),
    };
    uint8_t best = std::min_element(sizes.begin(), sizes.end()) - sizes.begin();

    CompressedData result;
    result.compression_metadata.push_back(best);
    if (best == Encoding::kRunLength) {
      auto [values, cnt] = CompressRunLength(column);
      result.int64_columns = {values, cnt};
    } else if (best == Encoding::kDictionary) {
      auto [unique, positions] = CompressDictionary(column);
      result.int64_columns = {unique, positions};
    } else if (best == Encoding::kFrameOfReference) {
      auto [min, diffs] = CompressFrameOfReference(column);
      result.int64_values = {min};
      result.int64_columns = {diffs};
    } else if (best == Encoding::kDelta) {
      auto [first, deltas] = CompressDelta(column);
      result.int64_values = {first};
      result.int64_columns = {deltas};
    } else {
      auto [bits, cnt, bytes] = CompressBitPacking(column);
      result.compression_metadata.push_back(bits);
      result.int64_values = {static_cast<int64_t>(cnt)};
      result.byte_columns = {bytes};
    }
    return result;
  }
  I64Column Decompress(const CompressedData& compressed_data) const override{
    uint8_t encoding = compressed_data.compression_metadata[0];
    if (encoding == Encoding::kRunLength) {
      return DecompressRunLength(compressed_data.int64_columns[0], compressed_data.int64_columns[1]);
    }
    if (encoding == Encoding::kDictionary) {
      return DecompressDictionary(compressed_data.int64_columns[0], compressed_data.int64_columns[1]);
    }
    if (encoding == Encoding::kFrameOfReference) {
      return DecompressFrameOfReference(compressed_data.int64_values[0], compressed_data.int64_columns[0]);
    }
    if (encoding == Encoding::kDelta) {
      return DecompressDelta(compressed_data.int64_values[0], compressed_data.int64_columns[0]);
    }
    return DecompressBitPacking(compressed_data.compression_metadata[1], compressed_data.int64_values[0], compressed_data.byte_columns[0]);
  }
};




}

std::shared_ptr<ICompressor> MakeAdaptiveCompressor() {
  return std::make_shared<AdaptiveCompressor>();
}

}  // namespace db
