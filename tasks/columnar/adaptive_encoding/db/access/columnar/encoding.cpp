#include "db/access/columnar/encoding.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <limits>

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


uint64_t EstimateRunLength(const I64Column& data) {
  uint64_t runs = 1;
  for (uint64_t i = 1; i < data.size(); i++) {
    if (data[i] != data[i - 1]) {
      runs++;
    }
  }
  return runs * 2 * sizeof(int64_t);
}

uint64_t EstimateDictionary(const I64Column& data) {
  std::unordered_set<int64_t> unique(data.begin(), data.end());
  return (unique.size() + data.size()) * sizeof(int64_t);
}

uint64_t EstimateFrameOfReference(const I64Column& data) {
  int64_t min = *std::min_element(data.begin(), data.end());
  int64_t max = *std::max_element(data.begin(), data.end());
  if (min < 0 && max > std::numeric_limits<int64_t>::max() + min) {
    return kBadEncoding;
  }
  return (data.size() + 1) * sizeof(int64_t);
}

uint64_t EstimateDelta(const I64Column& data) {
  for (uint64_t i = 1; i < data.size(); i++) {
    if (data[i - 1] < 0 && data[i] > std::numeric_limits<int64_t>::max() + data[i - 1]) {
      return kBadEncoding;
    }
    if (data[i - 1] >= 0 && data[i] < std::numeric_limits<int64_t>::min() + data[i - 1]) {
      return kBadEncoding;
    }
  }
  return data.size() * sizeof(int64_t);
}

uint64_t EstimateBitPacking(const I64Column& data) {
  int64_t max = *std::max_element(data.begin(), data.end());
  int64_t min = *std::min_element(data.begin(), data.end());
  if (min < 0 || max == 0) {
    return kBadEncoding;
  }
  uint64_t bits = 64 - __builtin_clzll(max);
  return sizeof(int8_t) + sizeof(uint64_t) + (data.size() * bits + 7) / 8;
}


std::pair<I64Column, I64Column> CompressRunLength(const I64Column& data) {
  I64Column values;
  I64Column cnt;
  for (int64_t value : data) {
    if (!values.empty() && values.back() == value) {
      cnt.back()++;
    } else {
      values.push_back(value);
      cnt.push_back(1);
    }
  }
  return {values, cnt};
}

I64Column DecompressRunLength(const I64Column& values, const I64Column& counters) {
  I64Column result;
  for (uint64_t i = 0; i < values.size(); i++) {
    for (uint64_t j = 0; j < counters[i]; j++) {
      result.push_back(values[i]);
    }
  }
  return result;
}

std::pair<I64Column, I64Column> CompressDictionary(const I64Column& data) {
  std::unordered_map<int64_t, int64_t> index;
  I64Column unique;
  I64Column positions;
  for (int64_t value : data) {
    if (index.find(value) == index.end()) {
      index[value] = unique.size();
      unique.push_back(value);
    }
    positions.push_back(index[value]);
  }
  return {unique, positions};
}

I64Column DecompressDictionary(const I64Column& unique_values, const I64Column& positions) {
  I64Column result;
  for (int64_t position : positions) {
    result.push_back(unique_values[position]);
  }
  return result;
}

std::pair<int64_t, I64Column> CompressFrameOfReference(const I64Column& data) {
  int64_t min_value = *std::min_element(data.begin(), data.end());
  I64Column diffs;
  for (int64_t value : data) {
    diffs.push_back(value - min_value);
  }
  return {min_value, diffs};
}

I64Column DecompressFrameOfReference(int64_t min_value, const I64Column& values) {
  I64Column result;
  for (int64_t diff : values) {
    result.push_back(min_value + diff);
  }
  return result;
}

std::pair<int64_t, I64Column> CompressDelta(const I64Column& data) {
  I64Column deltas;
  for (uint64_t i = 1; i < data.size(); i++) {
    deltas.push_back(data[i] - data[i - 1]);
  }
  return {data[0], deltas};
}

I64Column DecompressDelta(int64_t first_value, const I64Column& data) {
  I64Column result;
  result.push_back(first_value);
  for (int64_t delta : data) {
    result.push_back(result.back() + delta);
  }
  return result;
}

std::tuple<int8_t, uint64_t, U8Column> CompressBitPacking(const I64Column& data) {
  uint64_t bits = 64 - __builtin_clzll(*std::max_element(data.begin(), data.end()));
  uint64_t cnt = data.size();
  U8Column bytes((cnt * bits + 7) / 8);
  uint64_t pos = 0;
  for (int64_t value : data) {
    for (uint64_t j = 0; j < bits; j++, pos++) {
        bytes[pos / 8] |= ((value >> j) & 1) << (pos % 8);
    }
  }
  return {bits, cnt, bytes};
}

I64Column DecompressBitPacking(int8_t bits_per_element, uint64_t element_count, const U8Column& data) {
  I64Column result;
  uint64_t pos = 0;
  for (uint64_t i = 0; i < element_count; i++) {
    uint64_t v = 0;
    for (uint64_t j = 0; j < bits_per_element; j++, pos++) {
      v |= (static_cast<uint64_t>(data[pos / 8] >> (pos % 8)) & 1) << j;
    }
    result.push_back(v);
  }
  return result;
}

}  // namespace db
