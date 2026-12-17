#include "db/access/columnar/encoding.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>

#include "db/access/columnar/column.h"
#include "db/common/macro.h"

namespace db {

namespace {

int64_t CheckedAdd(int64_t lhs, int64_t rhs) {
  int64_t result;
  if (__builtin_add_overflow(lhs, rhs, &result)) {
    throw std::overflow_error("column encoding int64 addition overflow");
  }
  return result;
}

int64_t CheckedSubtract(int64_t lhs, int64_t rhs) {
  int64_t result;
  if (__builtin_sub_overflow(lhs, rhs, &result)) {
    throw std::overflow_error("column encoding int64 subtraction overflow");
  }
  return result;
}

}  // namespace

std::pair<I64Column, I64Column> CompressRunLength(const I64Column& data) { THROW_NOT_IMPLEMENTED; }

I64Column DecompressRunLength(const I64Column& values, const I64Column& counters) { THROW_NOT_IMPLEMENTED; }

std::pair<I64Column, I64Column> CompressDictionary(const I64Column& data) { THROW_NOT_IMPLEMENTED; }

I64Column DecompressDictionary(const I64Column& unique_values, const I64Column& positions) { THROW_NOT_IMPLEMENTED; }

std::pair<int64_t, I64Column> CompressFrameOfReference(const I64Column& data) { THROW_NOT_IMPLEMENTED; }

I64Column DecompressFrameOfReference(int64_t min_value, const I64Column& values) { THROW_NOT_IMPLEMENTED; }

std::pair<int64_t, I64Column> CompressDelta(const I64Column& data) { THROW_NOT_IMPLEMENTED; }

I64Column DecompressDelta(int64_t first_value, const I64Column& data) { THROW_NOT_IMPLEMENTED; }

std::tuple<int8_t, uint64_t, U8Column> CompressBitPacking(const I64Column& data) { THROW_NOT_IMPLEMENTED; }

I64Column DecompressBitPacking(int8_t bits_per_element, uint64_t element_count, const U8Column& data) {
  THROW_NOT_IMPLEMENTED;
}

}  // namespace db
