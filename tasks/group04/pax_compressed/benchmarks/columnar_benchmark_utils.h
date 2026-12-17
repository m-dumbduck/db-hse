#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <string_view>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "benchmark/benchmark.h"
#include "db/access/columnar/column.h"

namespace db::columnar_benchmark {

constexpr uint32_t kRandomSeed = 2101;
constexpr int64_t kValuesPerScaleFactor = 10'000;

enum class Distribution : int64_t { kRepeated, kLowCardinality, kNarrowRange, kMonotonic, kRandom };

inline I64Column MakeColumn(size_t size, Distribution distribution) {
  I64Column column;
  column.reserve(size);
  std::mt19937 random(kRandomSeed);

  switch (distribution) {
    case Distribution::kRepeated:
      for (size_t index = 0; index < size; ++index) {
        column.push_back(static_cast<int64_t>(index / 64));
      }
      break;
    case Distribution::kLowCardinality:
      for (size_t index = 0; index < size; ++index) {
        column.push_back(static_cast<int64_t>(random() % 8));
      }
      break;
    case Distribution::kNarrowRange:
      for (size_t index = 0; index < size; ++index) {
        column.push_back(1'000'000 + static_cast<int64_t>(random() % 32));
      }
      break;
    case Distribution::kMonotonic:
      for (size_t index = 0; index < size; ++index) {
        column.push_back(1'000'000 + static_cast<int64_t>(index));
      }
      break;
    case Distribution::kRandom:
      for (size_t index = 0; index < size; ++index) {
        column.push_back(static_cast<int64_t>(random()));
      }
      break;
  }
  return column;
}

inline void ReportValuesPerSecond(benchmark::State& state, size_t values_per_iteration) {
  const auto values = static_cast<double>(state.iterations()) * static_cast<double>(values_per_iteration);
  state.counters["values_per_second"] = benchmark::Counter(values, benchmark::Counter::kIsRate);
}

inline std::vector<char*> BenchmarkArguments(const std::vector<char*>& original_arguments) {
  std::vector<char*> result;
  result.reserve(original_arguments.size());
  result.push_back(original_arguments.front());
  for (size_t index = 1; index < original_arguments.size(); ++index) {
    const std::string_view argument(original_arguments[index]);
    if (argument.starts_with("--scale_factor=")) {
      continue;
    }
    if (argument == "--scale_factor") {
      ++index;
      continue;
    }
    result.push_back(original_arguments[index]);
  }
  return result;
}

}  // namespace db::columnar_benchmark

ABSL_FLAG(int64_t, scale_factor, 1, "Benchmark scale factor; one scale factor equals 10000 values");

template <typename RegisterBenchmarks>
int RunColumnarBenchmarks(int argc, char** argv, RegisterBenchmarks register_benchmarks) {
  const std::vector<char*> original_arguments(argv, argv + argc);
  std::vector<char*> positional_arguments;
  std::vector<absl::UnrecognizedFlag> unrecognized_flags;
  absl::ParseAbseilFlagsOnly(argc, argv, positional_arguments, unrecognized_flags);

  auto benchmark_arguments = db::columnar_benchmark::BenchmarkArguments(original_arguments);
  int benchmark_argc = static_cast<int>(benchmark_arguments.size());
  benchmark::Initialize(&benchmark_argc, benchmark_arguments.data());
  if (benchmark::ReportUnrecognizedArguments(benchmark_argc, benchmark_arguments.data())) {
    return 1;
  }

  const int64_t scale_factor = absl::GetFlag(FLAGS_scale_factor);
  if (scale_factor <= 0 ||
      scale_factor > std::numeric_limits<int64_t>::max() / db::columnar_benchmark::kValuesPerScaleFactor) {
    std::fprintf(stderr, "--scale_factor must be a positive integer\n");
    return 1;
  }

  register_benchmarks(scale_factor * db::columnar_benchmark::kValuesPerScaleFactor);
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
