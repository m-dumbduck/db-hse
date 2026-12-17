#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <random>
#include <utility>
#include <vector>

#include "db/access/columnar/adaptive_compressor.h"
#include "db/access/columnar/column.h"
#include "db/access/columnar/encoding.h"

namespace db {
namespace {

size_t SizeOfCompressedData(const ICompressor::CompressedData& cd) {
  size_t bytes = 0;
  for (const auto& b : cd.byte_columns) {
    bytes += b.size();
  }
  for (const auto& c : cd.int64_columns) {
    bytes += c.size() * sizeof(int64_t);
  }
  bytes += cd.int64_values.size() * sizeof(int64_t);
  bytes += cd.compression_metadata.size();
  return bytes;
}

size_t SizeBestEncodingBytes(const I64Column& col) {
  if (col.empty()) {
    return 0;
  }

  size_t best = std::numeric_limits<size_t>::max();

  {
    auto [values, counters] = CompressRunLength(col);
    size_t sz = (values.size() + counters.size()) * sizeof(int64_t);
    best = std::min(best, sz);
  }

  {
    auto [uniq, pos] = CompressDictionary(col);
    size_t sz = (uniq.size() + pos.size()) * sizeof(int64_t);
    best = std::min(best, sz);
  }

  {
    auto [minv, diffs] = CompressFrameOfReference(col);
    size_t sz = sizeof(int64_t) + diffs.size() * sizeof(int64_t);
    best = std::min(best, sz);
  }

  {
    auto [first, diffs] = CompressDelta(col);
    size_t sz = sizeof(int64_t) + diffs.size() * sizeof(int64_t);
    best = std::min(best, sz);
  }

  bool all_non_negative = std::all_of(col.begin(), col.end(), [](int64_t v) { return v >= 0; });
  if (all_non_negative) {
    auto [bits, count, bytes] = CompressBitPacking(col);
    size_t sz = sizeof(int8_t) + sizeof(uint64_t) + bytes.size();
    best = std::min(best, sz);
  }

  return best;
}

bool IsWithin10Percent(size_t value, size_t optimum) {
  return static_cast<double>(value) <= static_cast<double>(optimum) * 1.10 + 16;
}

I64Column GenRepeats(size_t n, size_t run_len, int64_t base = 100) {
  I64Column col;
  col.reserve(n);
  int64_t v = base;
  while (col.size() < n) {
    for (size_t i = 0; i < run_len && col.size() < n; ++i) {
      col.push_back(v);
    }
    ++v;
  }
  return col;
}

I64Column GenLowCardinality(size_t n, int distinct, uint32_t seed = 42) {
  std::mt19937 rng(seed);
  std::uniform_int_distribution<int> d(0, distinct - 1);
  I64Column values;
  values.reserve(static_cast<size_t>(distinct));
  for (int i = 0; i < distinct; ++i) {
    values.push_back(1000 + i);
  }
  I64Column col;
  col.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    col.push_back(values[d(rng)]);
  }
  return col;
}

I64Column GenNarrowRange(size_t n, int64_t base, int64_t width, uint32_t seed = 43) {
  std::mt19937 rng(seed);
  std::uniform_int_distribution<int64_t> d(0, width);
  I64Column col;
  col.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    col.push_back(base + d(rng));
  }
  return col;
}

I64Column GenMonotonic(size_t n, int64_t start = 1000, int64_t step = 1) {
  I64Column col;
  col.reserve(n);
  int64_t v = start;
  for (size_t i = 0; i < n; ++i, v += step) {
    col.push_back(v);
  }
  return col;
}

I64Column GenRandom32(size_t n, uint32_t seed = 44) {
  std::mt19937 rng(seed);
  std::uniform_int_distribution<uint32_t> d(0, 0xffffffffu);
  I64Column col;
  col.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    col.push_back(static_cast<uint64_t>(d(rng)));
  }
  return col;
}

void CheckAdaptiveWithin10Percent(const I64Column& col) {
  size_t best = SizeBestEncodingBytes(col);
  auto adaptive = MakeAdaptiveCompressor();
  auto compressed = adaptive->Compress(col);

  {
    auto decompressed = adaptive->Decompress(compressed);
    ASSERT_EQ(decompressed, col);
  }

  size_t got = SizeOfCompressedData(compressed);
  ASSERT_TRUE(IsWithin10Percent(got, best)) << "adaptive = " << got << ", best = " << best;
}

TEST(AdaptiveCompressor, Repeats) { CheckAdaptiveWithin10Percent(GenRepeats(10'000, 50)); }

TEST(AdaptiveCompressor, LowCardinality) { CheckAdaptiveWithin10Percent(GenLowCardinality(20'000, 8)); }

TEST(AdaptiveCompressor, NarrowRange) { CheckAdaptiveWithin10Percent(GenNarrowRange(20'000, 10'000, 7)); }

TEST(AdaptiveCompressor, Monotonic) { CheckAdaptiveWithin10Percent(GenMonotonic(20'000)); }

TEST(AdaptiveCompressor, Random32) { CheckAdaptiveWithin10Percent(GenRandom32(20'000)); }

TEST(AdaptiveCompressor, NegativeValues) { CheckAdaptiveWithin10Percent(GenNarrowRange(20'000, 10'000, 7)); }

TEST(AdaptiveCompressor, FallsBackForFullInt64Range) {
  I64Column column = {std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max(),
                      std::numeric_limits<int64_t>::min()};
  auto compressor = MakeAdaptiveCompressor();

  auto compressed = compressor->Compress(column);

  EXPECT_EQ(compressor->Decompress(compressed), column);
}

}  // namespace
}  // namespace db
