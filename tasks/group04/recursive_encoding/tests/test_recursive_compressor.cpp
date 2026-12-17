#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include "db/access/columnar/column.h"
#include "db/access/columnar/compressor.h"
#include "db/access/columnar/recursive_compressor.h"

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

I64Column Distribution1(size_t blocks, size_t block_len, int64_t start = 1000) {
  I64Column col;
  col.reserve(blocks * block_len);
  for (size_t b = 0; b < blocks; ++b) {
    int64_t v = start + static_cast<int64_t>(b) * 10;
    for (size_t i = 0; i < block_len; ++i) {
      col.push_back(v + static_cast<int64_t>(i % 8));
    }
  }

  for (size_t rep = 0; rep < 3; ++rep) {
    for (size_t i = 0; i < block_len; ++i) {
      col.push_back(col[col.size() - block_len]);
    }
  }
  return col;
}

I64Column Distribution2(size_t n_unique, size_t repeats_per_value, size_t rle_run, uint32_t seed = 7) {
  std::mt19937 rng(seed);
  I64Column dict;
  dict.reserve(n_unique);
  for (size_t i = 0; i < n_unique; ++i) {
    dict.push_back(10'000 + static_cast<int64_t>(i) * 3);
  }
  I64Column positions;
  positions.reserve(n_unique * repeats_per_value);
  for (size_t i = 0; i < n_unique; ++i) {
    for (size_t j = 0; j < repeats_per_value; ++j) {
      positions.push_back(static_cast<int64_t>(i));
    }
  }

  I64Column col;
  col.reserve(positions.size());
  size_t idx = 0;
  while (idx < positions.size()) {
    int64_t base = positions[idx];
    for (size_t k = 0; k < rle_run && idx < positions.size(); ++k, ++idx) {
      col.push_back(dict[static_cast<size_t>(base)]);
    }
  }
  return col;
}

I64Column Distribution3(size_t runs, size_t run_len) {
  I64Column col;
  col.reserve(runs * run_len);
  int64_t v = 0;
  for (size_t r = 0; r < runs; ++r) {
    for (size_t i = 0; i < run_len; ++i) {
      col.push_back(v);
    }
    v = (r % 4 == 3) ? v + 1 : v;
  }
  return col;
}

TEST(RecursiveCompressor, BeatsOneEncoding1) {
  I64Column col = Distribution1(100, 16);
  std::cerr << "elements: " << col.size() << std::endl;
  std::cerr << "uncompressed size: " << col.size() * sizeof(int64_t) << std::endl;

  auto recursive = MakeRecursiveCompressor();

  auto rd = recursive->Compress(col);
  size_t r_bytes = SizeOfCompressedData(rd);
  std::cerr << "compressed size (recursive): " << r_bytes << std::endl;

  {
    I64Column result = recursive->Decompress(rd);
    ASSERT_EQ(result, col);
  }

  EXPECT_LE(r_bytes, 700);
}

TEST(RecursiveCompressor, BeatsOneEncoding2) {
  I64Column col = Distribution2(256, 128, 32);
  std::cerr << "elements: " << col.size() << std::endl;
  std::cerr << "uncompressed size: " << col.size() * sizeof(int64_t) << std::endl;

  auto recursive = MakeRecursiveCompressor();

  auto rd = recursive->Compress(col);

  size_t r_bytes = SizeOfCompressedData(rd);
  std::cerr << "compressed size (recursive): " << r_bytes << std::endl;

  {
    I64Column result = recursive->Decompress(rd);
    ASSERT_EQ(result, col);
  }

  EXPECT_LT(r_bytes, 300);
}

TEST(RecursiveCompressor, BeatsOneEncoding3) {
  I64Column col = Distribution3(125, 160);
  std::cerr << "elements: " << col.size() << std::endl;
  std::cerr << "uncompressed size: " << col.size() * sizeof(int64_t) << std::endl;

  auto recursive = MakeRecursiveCompressor();

  auto rd = recursive->Compress(col);

  size_t r_bytes = SizeOfCompressedData(rd);
  std::cerr << "compressed size (recursive): " << r_bytes << std::endl;

  {
    I64Column result = recursive->Decompress(rd);
    ASSERT_EQ(result, col);
  }

  EXPECT_LT(r_bytes, 300);
}

TEST(RecursiveCompressor, FallsBackForFullInt64Range) {
  I64Column column = {std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max(),
                      std::numeric_limits<int64_t>::min()};
  auto compressor = MakeRecursiveCompressor();

  auto compressed = compressor->Compress(column);

  EXPECT_EQ(compressor->Decompress(compressed), column);
}

TEST(RecursiveCompressor, SampleIsBoundedStratifiedAndReproducible) {
  const RecursiveCompressionOptions options;
  EXPECT_TRUE(MakeCompressionSampleRanges(0, options).empty());
  for (size_t size : {1u, 639u, 640u}) {
    EXPECT_EQ(MakeCompressionSampleRanges(size, options), (std::vector<CompressionSampleRange>{{0, size}}));
  }
  for (size_t size : {641u, 64'000u, 1'000'000u}) {
    const auto ranges = MakeCompressionSampleRanges(size, options);
    EXPECT_EQ(ranges, MakeCompressionSampleRanges(size, options));
    ASSERT_EQ(ranges.size(), 10u);
    size_t start = 0;
    size_t sampled = 0;
    for (size_t i = 0; i < ranges.size(); ++i) {
      const size_t width = size / 10 + (i < size % 10 ? 1 : 0);
      EXPECT_GE(ranges[i].offset, start);
      EXPECT_LE(ranges[i].offset + ranges[i].count, start + width);
      EXPECT_EQ(ranges[i].count, 64u);
      sampled += ranges[i].count;
      start += width;
    }
    EXPECT_EQ(sampled, 640u);
  }
  auto another_seed = options;
  ++another_seed.seed;
  EXPECT_NE(MakeCompressionSampleRanges(64'000, options), MakeCompressionSampleRanges(64'000, another_seed));
}

TEST(RecursiveCompressor, EmptySingletonAndConstantInputs) {
  const auto compressor = MakeRecursiveCompressor();
  for (const auto& column : {I64Column{}, I64Column{0}, I64Column{-1}, I64Column(10'000, 0),
                             I64Column(10'000, std::numeric_limits<int64_t>::min())}) {
    const auto result = compressor->Compress(column);
    EXPECT_EQ(compressor->Decompress(result), column);
    EXPECT_LE(SizeOfCompressedData(result), column.size() * sizeof(int64_t) + 1);
  }
}

TEST(RecursiveCompressor, LookaheadMakesFrameOfReferenceUseful) {
  I64Column column;
  std::mt19937 random(2101);
  for (size_t i = 0; i < 64'000; ++i) {
    column.push_back(1'000'000'000'000LL + random() % 32);
  }
  const auto compressor = MakeRecursiveCompressor();
  const auto result = compressor->Compress(column);
  EXPECT_EQ(compressor->Decompress(result), column);
  // About five bits/value plus headers, versus forty bits for direct bit packing.
  EXPECT_LT(SizeOfCompressedData(result), column.size());
}

TEST(RecursiveCompressor, DeltaSamplesDoNotCreateDifferencesAcrossGaps) {
  I64Column column;
  for (int64_t i = -32768; i < 32768; ++i) {
    column.push_back(i * (int64_t{1} << 48));
  }
  const auto compressor = MakeRecursiveCompressor();
  const auto result = compressor->Compress(column);
  EXPECT_EQ(compressor->Decompress(result), column);
  EXPECT_LT(SizeOfCompressedData(result), 256u);
}

TEST(RecursiveCompressor, OutliersOutsideSampleCannotCorruptData) {
  constexpr size_t kSize = 64'000;
  const auto ranges = MakeCompressionSampleRanges(kSize, {});
  std::vector<bool> sampled(kSize);
  for (const auto& range : ranges) {
    std::fill(sampled.begin() + range.offset, sampled.begin() + range.offset + range.count, true);
  }
  const size_t outside = std::find(sampled.begin(), sampled.end(), false) - sampled.begin();
  ASSERT_LT(outside, kSize);
  const auto compressor = MakeRecursiveCompressor();
  for (int64_t outlier : {int64_t{-1}, std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max()}) {
    for (int pattern = 0; pattern < 3; ++pattern) {
      I64Column column(kSize);
      for (size_t i = 0; i < kSize; ++i) {
        column[i] = pattern == 0 ? static_cast<int64_t>(i % 16)
                                 : (pattern == 1 ? 1'000'000'000'000LL + i % 16 : static_cast<int64_t>(i));
      }
      column[outside] = outlier;
      const auto result = compressor->Compress(column);
      EXPECT_EQ(compressor->Decompress(result), column);
      EXPECT_LE(SizeOfCompressedData(result), column.size() * sizeof(int64_t) + 1);
    }
  }
}

TEST(RecursiveCompressor, LargeInputsWithRepeatedValuesCompressWell) {
  for (size_t size : {64'000u, 256'000u}) {
    SCOPED_TRACE(size);
    I64Column column(size);
    for (size_t i = 0; i < size; ++i) {
      column[i] = 1'000'000'000'000LL + static_cast<int64_t>((i / 128) % 31);
    }
    const auto compressor = MakeRecursiveCompressor();
    const auto result = compressor->Compress(column);
    EXPECT_EQ(compressor->Decompress(result), column);
    EXPECT_LT(SizeOfCompressedData(result), size / 4);
  }
}

TEST(RecursiveCompressor, DepthOptionsAndIndependentCalls) {
  const auto column = Distribution2(256, 128, 32);
  for (unsigned depth = 0; depth <= 3; ++depth) {
    SCOPED_TRACE(depth);
    const auto compressor = MakeRecursiveCompressor({.max_depth = depth});
    const auto first = compressor->Compress(column);
    const auto second = compressor->Compress(column);
    EXPECT_EQ(compressor->Decompress(first), column);
    EXPECT_EQ(first.byte_columns, second.byte_columns);
    EXPECT_EQ(first.int64_columns, second.int64_columns);
    EXPECT_EQ(first.int64_values, second.int64_values);
    EXPECT_EQ(first.compression_metadata, second.compression_metadata);
    if (depth == 0) {
      // Plain storage may use either integer or byte columns.
      EXPECT_GE(SizeOfCompressedData(first), column.size() * sizeof(int64_t));
    }
  }
}

TEST(RecursiveCompressor, DifferentSampleShapesAndChangingDistributions) {
  std::mt19937 random(42);
  I64Column column(64'000);
  for (size_t i = 0; i < column.size(); ++i) {
    column[i] = i < 1000 ? static_cast<int64_t>(random()) : static_cast<int64_t>(i / 128);
  }
  for (const auto& options :
       {RecursiveCompressionOptions{}, RecursiveCompressionOptions{.sample_count = 1, .sample_length = 640},
        RecursiveCompressionOptions{.sample_count = 640, .sample_length = 1}}) {
    const auto compressor = MakeRecursiveCompressor(options);
    const auto result = compressor->Compress(column);
    EXPECT_EQ(compressor->Decompress(result), column);
    EXPECT_LE(SizeOfCompressedData(result), column.size() * sizeof(int64_t) + 1);
  }
}

TEST(RecursiveCompressor, RandomInputsAcrossSeeds) {
  std::mt19937_64 random(314);
  for (uint32_t seed = 0; seed < 12; ++seed) {
    SCOPED_TRACE(seed);
    I64Column column(700 + random() % 1000);
    for (auto& value : column) {
      value = static_cast<int64_t>(random() % 100'000) - 50'000;
    }
    const auto compressor = MakeRecursiveCompressor({.seed = seed});
    const auto result = compressor->Compress(column);
    EXPECT_EQ(compressor->Decompress(result), column);
    EXPECT_LE(SizeOfCompressedData(result), column.size() * sizeof(int64_t) + 1);
  }
}

}  // namespace
}  // namespace db
