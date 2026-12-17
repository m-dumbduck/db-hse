#include <cstddef>
#include <cstdint>
#include <string>
#include <tuple>
#include <utility>

#include "benchmark/benchmark.h"
#include "benchmarks/columnar_benchmark_utils.h"
#include "db/access/columnar/column.h"
#include "db/access/columnar/encoding.h"
#include "db/common/macro.h"

namespace db {
namespace {

using columnar_benchmark::Distribution;

enum class Encoding : int64_t { kRunLength, kDictionary, kFrameOfReference, kDelta, kBitPacking };

Distribution InputDistribution(Encoding encoding) {
  switch (encoding) {
    case Encoding::kRunLength:
      return Distribution::kRepeated;
    case Encoding::kDictionary:
      return Distribution::kLowCardinality;
    case Encoding::kFrameOfReference:
      return Distribution::kNarrowRange;
    case Encoding::kDelta:
      return Distribution::kMonotonic;
    case Encoding::kBitPacking:
      return Distribution::kNarrowRange;
    default:
      THROW_NOT_IMPLEMENTED;
  }
}

double CompressedBytes(Encoding encoding, const I64Column& column) {
  switch (encoding) {
    case Encoding::kRunLength: {
      const auto [values, counts] = CompressRunLength(column);
      return static_cast<double>((values.size() + counts.size()) * sizeof(int64_t));
    }
    case Encoding::kDictionary: {
      const auto [values, positions] = CompressDictionary(column);
      return static_cast<double>((values.size() + positions.size()) * sizeof(int64_t));
    }
    case Encoding::kFrameOfReference: {
      const auto [minimum, differences] = CompressFrameOfReference(column);
      return static_cast<double>(sizeof(minimum) + differences.size() * sizeof(int64_t));
    }
    case Encoding::kDelta: {
      const auto [first, differences] = CompressDelta(column);
      return static_cast<double>(sizeof(first) + differences.size() * sizeof(int64_t));
    }
    case Encoding::kBitPacking: {
      const auto [bits, count, bytes] = CompressBitPacking(column);
      return static_cast<double>(sizeof(bits) + sizeof(count) + bytes.size());
    }
    default:
      THROW_NOT_IMPLEMENTED;
  }
}

void Compress(benchmark::State& state, Encoding encoding) {
  const auto size = static_cast<size_t>(state.range(0));
  const auto column = columnar_benchmark::MakeColumn(size, InputDistribution(encoding));

  for (auto _ : state) {
    switch (encoding) {
      case Encoding::kRunLength:
        benchmark::DoNotOptimize(CompressRunLength(column));
        break;
      case Encoding::kDictionary:
        benchmark::DoNotOptimize(CompressDictionary(column));
        break;
      case Encoding::kFrameOfReference:
        benchmark::DoNotOptimize(CompressFrameOfReference(column));
        break;
      case Encoding::kDelta:
        benchmark::DoNotOptimize(CompressDelta(column));
        break;
      case Encoding::kBitPacking:
        benchmark::DoNotOptimize(CompressBitPacking(column));
        break;
      default:
        THROW_NOT_IMPLEMENTED;
    }
  }

  state.counters["compression_ratio"] = CompressedBytes(encoding, column) / (column.size() * sizeof(int64_t));
  columnar_benchmark::ReportValuesPerSecond(state, size);
}

void Decompress(benchmark::State& state, Encoding encoding) {
  const auto size = static_cast<size_t>(state.range(0));
  const auto column = columnar_benchmark::MakeColumn(size, InputDistribution(encoding));

  switch (encoding) {
    case Encoding::kRunLength: {
      const auto compressed = CompressRunLength(column);
      for (auto _ : state) {
        benchmark::DoNotOptimize(DecompressRunLength(compressed.first, compressed.second));
      }
      break;
    }
    case Encoding::kDictionary: {
      const auto compressed = CompressDictionary(column);
      for (auto _ : state) {
        benchmark::DoNotOptimize(DecompressDictionary(compressed.first, compressed.second));
      }
      break;
    }
    case Encoding::kFrameOfReference: {
      const auto compressed = CompressFrameOfReference(column);
      for (auto _ : state) {
        benchmark::DoNotOptimize(DecompressFrameOfReference(compressed.first, compressed.second));
      }
      break;
    }
    case Encoding::kDelta: {
      const auto compressed = CompressDelta(column);
      for (auto _ : state) {
        benchmark::DoNotOptimize(DecompressDelta(compressed.first, compressed.second));
      }
      break;
    }
    case Encoding::kBitPacking: {
      const auto compressed = CompressBitPacking(column);
      for (auto _ : state) {
        benchmark::DoNotOptimize(
            DecompressBitPacking(std::get<0>(compressed), std::get<1>(compressed), std::get<2>(compressed)));
      }
      break;
    }
  }

  state.counters["compression_ratio"] = CompressedBytes(encoding, column) / (column.size() * sizeof(int64_t));
  columnar_benchmark::ReportValuesPerSecond(state, size);
}

}  // namespace

void RegisterEncodingBenchmarks(int64_t value_count) {
  const std::pair<const char*, Encoding> encodings[] = {{"RunLength", Encoding::kRunLength},
                                                        {"Dictionary", Encoding::kDictionary},
                                                        {"FrameOfReference", Encoding::kFrameOfReference},
                                                        {"Delta", Encoding::kDelta},
                                                        {"BitPacking", Encoding::kBitPacking}};
  for (const auto& [name, encoding] : encodings) {
    benchmark::RegisterBenchmark((std::string("Compress/") + name).c_str(), Compress, encoding)->Arg(value_count);
    benchmark::RegisterBenchmark((std::string("Decompress/") + name).c_str(), Decompress, encoding)->Arg(value_count);
  }
}

}  // namespace db

int main(int argc, char** argv) { return RunColumnarBenchmarks(argc, argv, db::RegisterEncodingBenchmarks); }
