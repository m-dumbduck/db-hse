#pragma once

#include <tuple>
#include <limits>

#include "db/access/columnar/column.h"

namespace db {

constexpr uint64_t kBadEncoding = std::numeric_limits<uint64_t>::max();

uint64_t EstimateRunLength(const I64Column&);

uint64_t EstimateDictionary(const I64Column&);

uint64_t EstimateFrameOfReference(const I64Column&);

uint64_t EstimateDelta(const I64Column&);

uint64_t EstimateBitPacking(const I64Column&);

// Run-length encoding: compress consecutive repeated values.
// Returns (values, counters) where values[i] appears counters[i] times.
std::pair<I64Column, I64Column> CompressRunLength(const I64Column&);
I64Column DecompressRunLength(const I64Column&, const I64Column&);

// Dictionary encoding: replace values with indices into a unique value dictionary.
// Returns (unique_values, positions) where positions[i] is the index into unique_values.
std::pair<I64Column, I64Column> CompressDictionary(const I64Column&);
I64Column DecompressDictionary(const I64Column&, const I64Column&);

// Frame-of-reference encoding: store min_value and differences from it.
// Returns (min_value, differences) where original[i] = min_value + differences[i].
// Throws std::overflow_error if a difference or reconstructed value does not fit int64_t.
std::pair<int64_t, I64Column> CompressFrameOfReference(const I64Column&);
I64Column DecompressFrameOfReference(int64_t, const I64Column&);

// Delta encoding: store first value and differences between consecutive elements.
// Returns (first_value, deltas) where deltas[i] = original[i+1] - original[i] for i>=0.
// Throws std::overflow_error if a delta or reconstructed value does not fit int64_t.
std::pair<int64_t, I64Column> CompressDelta(const I64Column&);
I64Column DecompressDelta(int64_t, const I64Column&);

// Bit packing: store values using minimal number of bits required by max value.
// Returns (bits_per_element, element_count, packed_bytes).
// Only applicable to non-negative values; behavior is undefined for negative inputs.
std::tuple<int8_t, uint64_t, U8Column> CompressBitPacking(const I64Column&);
I64Column DecompressBitPacking(int8_t, uint64_t, const U8Column&);

}  // namespace db
