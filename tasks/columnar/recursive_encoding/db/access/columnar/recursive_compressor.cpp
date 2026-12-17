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

namespace {


enum Encoding : uint8_t {
  kRunLength = 0,
  kDictionary = 1,
  kFrameOfReference = 2,
  kDelta = 3,
  kBitPacking = 4,
  kRaw = 5
};


class RecursiveCompressor : public ICompressor {
 public:
  explicit RecursiveCompressor(RecursiveCompressionOptions options) : options_(options) {}

  CompressedData Compress(const I64Column& column) const override {
    return CompressNode(column, options_.max_depth);
  }

  I64Column Decompress(const CompressedData& compressed_data) const override {
    Position c;
    return DecompressNode(compressed_data, c);
  }
  

 private:
  struct Position {
    uint64_t metadata = 0;
    uint64_t value = 0;
    uint64_t int64_column = 0;
    uint64_t byte_column = 0;
  };

  RecursiveCompressionOptions options_;

  uint64_t GetSize(const ICompressor::CompressedData& d) const {
    uint64_t bytes = 0;
    for (const auto& b : d.byte_columns) {
      bytes += b.size();
    }
    for (const auto& c : d.int64_columns) {
      bytes += c.size() * sizeof(int64_t);
    }
    bytes += d.int64_values.size() * sizeof(int64_t);
    bytes += d.compression_metadata.size();
    return bytes;
  }

  void AppendData(ICompressor::CompressedData& to, const ICompressor::CompressedData& from) const {
    to.byte_columns.insert(to.byte_columns.end(), from.byte_columns.begin(), from.byte_columns.end());
    to.int64_columns.insert(to.int64_columns.end(), from.int64_columns.begin(), from.int64_columns.end());
    to.int64_values.insert(to.int64_values.end(), from.int64_values.begin(), from.int64_values.end());
    to.compression_metadata.insert(to.compression_metadata.end(), from.compression_metadata.begin(), from.compression_metadata.end());
  }

  ICompressor::CompressedData CompressNode(const I64Column& column, unsigned depth) const {
    ICompressor::CompressedData best;
    best.compression_metadata.push_back(kRaw);
    best.int64_columns.push_back(column);

    if (depth == 0 || column.empty()) {
      return best;
    }

    {
      auto [values, counters] = CompressRunLength(column);
      ICompressor::CompressedData d;
      d.compression_metadata.push_back(kRunLength);
      AppendData(d, CompressNode(values, depth - 1));
      AppendData(d, CompressNode(counters, depth - 1));
      if (GetSize(d) < GetSize(best)) {
        best = d;
      }
    }
    {
      auto [unique, positions] = CompressDictionary(column);
      ICompressor::CompressedData d;
      d.compression_metadata.push_back(kDictionary);
      AppendData(d, CompressNode(unique, depth - 1));
      AppendData(d, CompressNode(positions, depth - 1));
      if (GetSize(d) < GetSize(best)) {
        best = d;
      }
    }
    if (EstimateFrameOfReference(column) != kBadEncoding) {
      auto [min, diffs] = CompressFrameOfReference(column);
      ICompressor::CompressedData d;
      d.compression_metadata.push_back(kFrameOfReference);
      d.int64_values.push_back(min);
      AppendData(d, CompressNode(diffs, depth - 1));
      if (GetSize(d) < GetSize(best)) {
        best = d;
      }
    }
    if (EstimateDelta(column) != kBadEncoding) {
      auto [first, deltas] = CompressDelta(column);
      ICompressor::CompressedData d;
      d.compression_metadata.push_back(kDelta);
      d.int64_values.push_back(first);
      AppendData(d, CompressNode(deltas, depth - 1));
      if (GetSize(d) < GetSize(best)) {
        best = d;
      }
    }
    if (EstimateBitPacking(column) != kBadEncoding) {
      auto [bits, count, bytes] = CompressBitPacking(column);
      ICompressor::CompressedData d;
      d.compression_metadata.push_back(kBitPacking);
      d.compression_metadata.push_back(bits);
      d.int64_values.push_back(count);
      d.byte_columns.push_back(bytes);
      if (GetSize(d) < GetSize(best)) {
        best = d;
      }
    }
    return best;
  }

  I64Column DecompressNode(const ICompressor::CompressedData& d, Position& pos) const {
    uint8_t encoding = d.compression_metadata[pos.metadata++];
    if (encoding == kRaw) {
      return d.int64_columns[pos.int64_column++];
    }
    if (encoding == kRunLength) {
      I64Column values = DecompressNode(d, pos);
      I64Column counters = DecompressNode(d, pos);
      return DecompressRunLength(values, counters);
    }
    if (encoding == kDictionary) {
      I64Column unique = DecompressNode(d, pos);
      I64Column positions = DecompressNode(d, pos);
      return DecompressDictionary(unique, positions);
    }
    if (encoding == kFrameOfReference) {
      int64_t min = d.int64_values[pos.value++];
      I64Column diffs = DecompressNode(d, pos);
      return DecompressFrameOfReference(min, diffs);
    }
    if (encoding == kDelta) {
      int64_t first = d.int64_values[pos.value++];
      I64Column deltas = DecompressNode(d, pos);
      return DecompressDelta(first, deltas);
    }
    uint8_t bits = d.compression_metadata[pos.metadata++];
    uint64_t count = d.int64_values[pos.value++];
    return DecompressBitPacking(bits, count, d.byte_columns[pos.byte_column++]);
  }
};




}




std::vector<CompressionSampleRange> MakeCompressionSampleRanges(size_t size,
                                                                const RecursiveCompressionOptions& options) {
  if (size == 0) {
    return {};
  }
  if (size <= options.sample_count * options.sample_length) {
    return {{0, size}};
  }
  std::mt19937 rnd(options.seed);
  std::vector<CompressionSampleRange> ranges;
  uint64_t start = 0;
  for (uint64_t i = 0; i < options.sample_count; i++) {
    uint64_t width = size / options.sample_count + (i < size % options.sample_count);
    ranges.push_back({start + rnd() % (width - options.sample_length + 1), options.sample_length});
    start += width;
  }
  return ranges;
}

std::shared_ptr<ICompressor> MakeRecursiveCompressor(RecursiveCompressionOptions options) {
  return std::make_shared<RecursiveCompressor>(options);
}

}  // namespace db
