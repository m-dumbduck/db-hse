#include "db/access/columnar/column.h"
#include "db/access/columnar/encoding.h"
#include "gtest/gtest.h"

namespace db {

TEST(RunLength, Compress) {
  I64Column data = {1, 1, 1, 2, 2, 3, 3, 2, 2, 2, 2, 2};

  auto [values, counters] = CompressRunLength(data);

  I64Column expected_values = I64Column{1, 2, 3, 2};
  I64Column expected_counters = I64Column{3, 2, 2, 5};

  EXPECT_EQ(values, expected_values);
  EXPECT_EQ(counters, expected_counters);
}

TEST(RunLength, Decompress) {
  I64Column values = I64Column{1, 2, 3, 2};
  I64Column counters = I64Column{3, 2, 2, 5};

  I64Column result = DecompressRunLength(values, counters);

  I64Column expected = {1, 1, 1, 2, 2, 3, 3, 2, 2, 2, 2, 2};

  EXPECT_EQ(result, expected);
}

TEST(Dictionary, Compress) {
  I64Column data = {2101, 5, 42, 42, 5, 42, 42, 2101, 5, 42, 2101};

  auto [unique_values, positions] = CompressDictionary(data);

  I64Column expected_unique_values = {2101, 5, 42};
  I64Column expected_positions = {0, 1, 2, 2, 1, 2, 2, 0, 1, 2, 0};

  EXPECT_EQ(unique_values, expected_unique_values);
  EXPECT_EQ(positions, expected_positions);
}

TEST(Dictionary, Decompress) {
  I64Column unique_values = {2101, 5, 42};
  I64Column positions = {0, 1, 2, 2, 1, 2, 2, 0, 1, 2, 0};

  I64Column result = DecompressDictionary(unique_values, positions);

  I64Column expected = {2101, 5, 42, 42, 5, 42, 42, 2101, 5, 42, 2101};

  EXPECT_EQ(result, expected);
}

TEST(FrameOfReference, Compress) {
  I64Column data = {102, 100, 101, 103, 102, 101, 102, 103};

  auto [min_value, differences] = CompressFrameOfReference(data);

  int64_t expected_min_value = 100;
  I64Column expected_differences = {2, 0, 1, 3, 2, 1, 2, 3};

  EXPECT_EQ(min_value, expected_min_value);
  EXPECT_EQ(differences, expected_differences);
}

TEST(FrameOfReference, Decompress) {
  int64_t min_value = 100;
  I64Column differences = {2, 0, 1, 3, 2, 1, 2, 3};

  I64Column result = DecompressFrameOfReference(min_value, differences);

  I64Column expected = {102, 100, 101, 103, 102, 101, 102, 103};

  EXPECT_EQ(result, expected);
}

TEST(Delta, Compress) {
  I64Column data = {102, 100, 101, 103, 102, 101, 102, 103};

  auto [first_value, differences] = CompressDelta(data);

  int64_t expected_first_value = 102;
  I64Column expected_differences = {-2, 1, 2, -1, -1, 1, 1};

  EXPECT_EQ(first_value, expected_first_value);
  EXPECT_EQ(differences, expected_differences);
}

TEST(Delta, Decompress) {
  int64_t first_value = 102;
  I64Column differences = {-2, 1, 2, -1, -1, 1, 1};

  I64Column result = DecompressDelta(first_value, differences);

  I64Column expected = {102, 100, 101, 103, 102, 101, 102, 103};

  EXPECT_EQ(result, expected);
}

TEST(BitPacking, Compress) {
  I64Column data = {2101, 5, 42, 42, 5, 42, 42, 2101, 5, 42, 2101};

  auto [bits_per_element, value_count, bytes] = CompressBitPacking(data);

  int8_t expected_bits_per_element = 12;
  uint64_t expected_value_count = 11;
  U8Column expected_bytes{0x35, 0x58, 0x00, 0x2a, 0xa0, 0x02, 0x05, 0xa0, 0x02,
                          0x2a, 0x50, 0x83, 0x05, 0xa0, 0x02, 0x35, 0x08};

  EXPECT_EQ(bits_per_element, expected_bits_per_element);
  EXPECT_EQ(value_count, expected_value_count);
  EXPECT_EQ(bytes, expected_bytes);
}

TEST(BitPacking, Decompress) {
  int8_t bits_per_element = 12;
  uint64_t value_count = 11;
  U8Column bytes{0x35, 0x58, 0x00, 0x2a, 0xa0, 0x02, 0x05, 0xa0, 0x02, 0x2a, 0x50, 0x83, 0x05, 0xa0, 0x02, 0x35, 0x08};

  I64Column result = DecompressBitPacking(bits_per_element, value_count, bytes);

  I64Column expected = {2101, 5, 42, 42, 5, 42, 42, 2101, 5, 42, 2101};

  EXPECT_EQ(result, expected);
}

TEST(BitPacking, HandlesValuesLargerThan32Bits) {
  I64Column data = {(1ll << 33) + 123, (1ll << 34) + 456, (1ll << 35) + 789, (1ll << 36) + 42};

  auto [bits, count, bytes] = CompressBitPacking(data);
  ASSERT_GE(bits, 36);
  ASSERT_EQ(count, data.size());

  I64Column roundtrip = DecompressBitPacking(bits, count, bytes);
  EXPECT_EQ(roundtrip, data);
}

TEST(BitPacking, SmallValuesCompress) {
  I64Column data = {0, 1, 3, 2, 3, 0};

  auto [bits_per_element, value_count, bytes] = CompressBitPacking(data);

  int8_t expected_bits_per_element = 2;
  uint64_t expected_value_count = 6;
  U8Column expected_bytes{0xb4, 0x03};

  EXPECT_EQ(bits_per_element, expected_bits_per_element);
  EXPECT_EQ(value_count, expected_value_count);
  EXPECT_EQ(bytes, expected_bytes);
}

TEST(BitPacking, SmallValuesDecompress) {
  int8_t bits_per_element = 2;
  uint64_t value_count = 6;
  U8Column bytes{0xb4, 0x03};

  I64Column result = DecompressBitPacking(bits_per_element, value_count, bytes);

  I64Column expected = {0, 1, 3, 2, 3, 0};

  EXPECT_EQ(result, expected);
}

}  // namespace db
