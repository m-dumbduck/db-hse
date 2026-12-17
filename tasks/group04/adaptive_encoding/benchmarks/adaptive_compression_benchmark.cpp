#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "benchmark/benchmark.h"
#include "benchmarks/columnar_benchmark_utils.h"
#include "db/access/columnar/adaptive_compressor.h"
#include "db/access/columnar/column.h"
#include "db/access/columnar/compressor.h"

namespace db {
namespace {

using columnar_benchmark::Distribution;

size_t CompressedSize(const ICompressor::CompressedData& data) {
  size_t size = data.compression_metadata.size() + data.int64_values.size() * sizeof(int64_t);
  for (const auto& column : data.byte_columns) {
    size += column.size();
  }
  for (const auto& column : data.int64_columns) {
    size += column.size() * sizeof(int64_t);
  }
  return size;
}

void Compress(benchmark::State& state, Distribution distribution) {
  const auto size = static_cast<size_t>(state.range(0));
  const auto column = columnar_benchmark::MakeColumn(size, distribution);
  const auto compressor = MakeAdaptiveCompressor();
  size_t compressed_size = 0;

  for (auto _ : state) {
    auto compressed = compressor->Compress(column);
    compressed_size = CompressedSize(compressed);
    benchmark::DoNotOptimize(compressed);
  }

  state.counters["compression_ratio"] = static_cast<double>(compressed_size) / (column.size() * sizeof(int64_t));
  columnar_benchmark::ReportValuesPerSecond(state, size);
}

void Decompress(benchmark::State& state, Distribution distribution) {
  const auto size = static_cast<size_t>(state.range(0));
  const auto column = columnar_benchmark::MakeColumn(size, distribution);
  const auto compressor = MakeAdaptiveCompressor();
  const auto compressed = compressor->Compress(column);

  for (auto _ : state) {
    auto decompressed = compressor->Decompress(compressed);
    benchmark::DoNotOptimize(decompressed);
  }

  state.counters["compression_ratio"] =
      static_cast<double>(CompressedSize(compressed)) / (column.size() * sizeof(int64_t));
  columnar_benchmark::ReportValuesPerSecond(state, size);
}

}  // namespace

void RegisterAdaptiveCompressionBenchmarks(int64_t value_count) {
  const std::pair<const char*, Distribution> distributions[] = {
      {"Repeated", Distribution::kRepeated},       {"LowCardinality", Distribution::kLowCardinality},
      {"NarrowRange", Distribution::kNarrowRange}, {"Monotonic", Distribution::kMonotonic},
      {"Random", Distribution::kRandom},
  };
  for (const auto& [name, distribution] : distributions) {
    benchmark::RegisterBenchmark((std::string("Compress/") + name).c_str(), Compress, distribution)->Arg(value_count);
    benchmark::RegisterBenchmark((std::string("Decompress/") + name).c_str(), Decompress, distribution)
        ->Arg(value_count);
  }
}

}  // namespace db

int main(int argc, char** argv) { return RunColumnarBenchmarks(argc, argv, db::RegisterAdaptiveCompressionBenchmarks); }
