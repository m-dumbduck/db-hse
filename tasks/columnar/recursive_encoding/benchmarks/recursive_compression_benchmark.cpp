#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <utility>

#include "benchmark/benchmark.h"
#include "benchmarks/columnar_benchmark_utils.h"
#include "db/access/columnar/column.h"
#include "db/access/columnar/compressor.h"
#include "db/access/columnar/recursive_compressor.h"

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

void Compress(benchmark::State& state, Distribution distribution, size_t sample_count, size_t sample_length,
              bool changing_distribution) {
  const auto size = static_cast<size_t>(state.range(0));
  auto column = columnar_benchmark::MakeColumn(size, distribution);
  if (changing_distribution) {
    std::mt19937 random(2101);
    for (size_t i = 0; i < size / 10; ++i) {
      column[i] = random();
    }
  }
  const auto compressor = MakeRecursiveCompressor({.sample_count = sample_count, .sample_length = sample_length});
  size_t compressed_size = 0;

  for (auto _ : state) {
    auto result = compressor->Compress(column);
    compressed_size = CompressedSize(result);
    benchmark::DoNotOptimize(result);
  }

  state.counters["compression_ratio"] = static_cast<double>(compressed_size) / (column.size() * sizeof(int64_t));
  columnar_benchmark::ReportValuesPerSecond(state, size);
}

void Decompress(benchmark::State& state, Distribution distribution) {
  const auto size = static_cast<size_t>(state.range(0));
  const auto column = columnar_benchmark::MakeColumn(size, distribution);
  const auto compressor = MakeRecursiveCompressor();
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

void RegisterRecursiveCompressionBenchmarks(int64_t value_count) {
  const std::pair<const char*, Distribution> distributions[] = {
      {"Repeated", Distribution::kRepeated},       {"LowCardinality", Distribution::kLowCardinality},
      {"NarrowRange", Distribution::kNarrowRange}, {"Monotonic", Distribution::kMonotonic},
      {"Random", Distribution::kRandom},
  };
  for (const auto& [name, distribution] : distributions) {
    for (const auto& [count, length] : {std::pair<size_t, size_t>{10, 64}, {1, 640}, {640, 1}}) {
      const auto label = std::string("Compress/") + name + "/" + std::to_string(count) + "x" + std::to_string(length);
      benchmark::RegisterBenchmark(label.c_str(), Compress, distribution, count, length, false)->Arg(value_count);
    }
    benchmark::RegisterBenchmark((std::string("Decompress/") + name).c_str(), Decompress, distribution)
        ->Arg(value_count);
  }
  for (const auto& [count, length] : {std::pair<size_t, size_t>{10, 64}, {1, 640}, {640, 1}}) {
    const auto label =
        std::string("Compress/ChangingDistribution/") + std::to_string(count) + "x" + std::to_string(length);
    benchmark::RegisterBenchmark(label.c_str(), Compress, Distribution::kRepeated, count, length, true)
        ->Arg(value_count);
  }
}

}  // namespace db

int main(int argc, char** argv) {
  return RunColumnarBenchmarks(argc, argv, db::RegisterRecursiveCompressionBenchmarks);
}
