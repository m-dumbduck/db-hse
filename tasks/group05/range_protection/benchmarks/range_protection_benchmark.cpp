#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <random>
#include <string_view>
#include <vector>

#include "benchmark/benchmark.h"
#include "db/concurrency/range/range_protection.h"

namespace db::concurrency {
namespace {

constexpr size_t kTransactionCount = 250;
constexpr size_t kRangesPerTransaction = 5000;
constexpr uint32_t kSeed = 2101;
constexpr uint64_t kKeySpace = uint64_t{1} << 32;
constexpr uint64_t kMaxRangeLength = uint64_t{1} << 17;
constexpr size_t kQueryCount = 4096;
constexpr double kRequiredProtectsPerSecond = 100000;
constexpr double kRequiredLookupsPerSecond = 30000;

using Key = RangeProtection::Key;
using TransactionId = RangeProtection::TransactionId;

struct Entry {
  uint64_t left;
  uint64_t right;
  size_t transaction;
};

struct Input {
  std::vector<Entry> entries;
  std::vector<TransactionId> transaction_ids;
};

struct ReadWorkload {
  RangeProtection protection;
  std::vector<Key> queries;
  double average_matches = 0;
};

Key EncodeUint64(uint64_t value) {
  Key result(sizeof(value));
  for (size_t index = 0; index < result.size(); ++index) {
    const size_t shift = (result.size() - index - 1) * 8;
    result[index] = static_cast<uint8_t>(value >> shift);
  }
  return result;
}

Input MakeInput() {
  Input input;
  input.entries.reserve(kTransactionCount * kRangesPerTransaction);
  input.transaction_ids.reserve(kTransactionCount);

  std::mt19937_64 random(kSeed);
  std::uniform_int_distribution<uint64_t> left_distribution(0, kKeySpace - kMaxRangeLength - 1);
  std::uniform_int_distribution<uint64_t> length_distribution(1, kMaxRangeLength);
  for (size_t transaction = 0; transaction < kTransactionCount; ++transaction) {
    input.transaction_ids.push_back(EncodeUint64(transaction));
    for (size_t range = 0; range < kRangesPerTransaction; ++range) {
      const uint64_t left = left_distribution(random);
      input.entries.push_back({.left = left, .right = left + length_distribution(random), .transaction = transaction});
    }
  }
  return input;
}

const Input& GetInput() {
  static const Input input = MakeInput();
  return input;
}

ReadWorkload MakeReadWorkload() {
  const Input& input = GetInput();
  ReadWorkload workload;
  workload.queries.reserve(kQueryCount);

  for (const Entry& entry : input.entries) {
    workload.protection.Protect(input.transaction_ids[entry.transaction],
                                {.left = EncodeUint64(entry.left), .right = EncodeUint64(entry.right)});
  }

  std::mt19937_64 random(kSeed + 1);
  std::uniform_int_distribution<uint64_t> query_distribution(0, kKeySpace - 1);
  uint64_t total_matches = 0;
  for (size_t query = 0; query < kQueryCount; ++query) {
    workload.queries.push_back(EncodeUint64(query_distribution(random)));
    total_matches += workload.protection.FindAffectedTransactions(workload.queries.back(), {}).size();
  }
  std::shuffle(workload.queries.begin(), workload.queries.end(), random);

  workload.average_matches = static_cast<double>(total_matches) / static_cast<double>(workload.queries.size());
  return workload;
}

const ReadWorkload& GetReadWorkload() {
  static const ReadWorkload workload = MakeReadWorkload();
  return workload;
}

void Protect(benchmark::State& state) {
  const Input& input = GetInput();
  for (auto _ : state) {
    state.PauseTiming();
    auto protection = std::make_unique<RangeProtection>();
    state.ResumeTiming();
    for (const Entry& entry : input.entries) {
      protection->Protect(input.transaction_ids[entry.transaction],
                          {.left = EncodeUint64(entry.left), .right = EncodeUint64(entry.right)});
    }
    benchmark::DoNotOptimize(protection);
    state.PauseTiming();
    protection.reset();
    state.ResumeTiming();
  }

  state.counters["ranges/batch"] = static_cast<double>(input.entries.size());
  state.counters["required/s"] = kRequiredProtectsPerSecond;
  state.SetItemsProcessed(state.iterations() * input.entries.size());
}

void Lookup(benchmark::State& state) {
  const ReadWorkload& workload = GetReadWorkload();
  size_t query_index = 0;
  for (auto _ : state) {
    const Key& query = workload.queries[query_index++ % workload.queries.size()];
    auto result = workload.protection.FindAffectedTransactions(query, {});
    benchmark::DoNotOptimize(result);
  }

  state.counters["intervals"] = static_cast<double>(GetInput().entries.size());
  state.counters["matches/op"] = workload.average_matches;
  state.counters["required/s"] = kRequiredLookupsPerSecond;
  state.SetItemsProcessed(state.iterations());
}

void RegisterBenchmarks() {
  benchmark::RegisterBenchmark("WRITE/Protect", Protect)->Unit(benchmark::kMillisecond)->MinTime(1.0);
  benchmark::RegisterBenchmark("READ/Lookup", Lookup)->Unit(benchmark::kMicrosecond)->MinTime(1.0);
}

class ThroughputCheckingReporter : public benchmark::ConsoleReporter {
 public:
  void ReportRuns(const std::vector<Run>& reports) override {
    benchmark::ConsoleReporter::ReportRuns(reports);
    for (const Run& run : reports) {
      if (!ShouldCheck(run)) {
        continue;
      }

      const auto throughput = run.counters.find("items_per_second");
      if (throughput == run.counters.end()) {
        failed_ = true;
        GetErrorStream() << "[THROUGHPUT FAIL] " << run.benchmark_name() << ": throughput is missing\n";
        continue;
      }

      const double required_throughput = RequiredThroughput(run);
      const bool passed = throughput->second.value >= required_throughput;
      GetOutputStream() << "[THROUGHPUT " << (passed ? "PASS" : "FAIL") << "] " << run.run_name.function_name << ": "
                        << std::fixed << std::setprecision(0) << throughput->second.value << " " << OperationName(run)
                        << "/s, required " << required_throughput << "\n";
      failed_ |= !passed;
    }
  }

  bool Failed() const { return failed_; }

 private:
  static bool ShouldCheck(const Run& run) {
    const std::string_view name = run.run_name.function_name;
    const bool required_benchmark = name == "WRITE/Protect" || name == "READ/Lookup";
    if (!required_benchmark || run.skipped != benchmark::internal::NotSkipped) {
      return false;
    }
    if (run.repetitions <= 1) {
      return run.run_type == Run::RT_Iteration;
    }
    return run.run_type == Run::RT_Aggregate && run.aggregate_name == "median";
  }

  static double RequiredThroughput(const Run& run) {
    return run.run_name.function_name.starts_with("WRITE/") ? kRequiredProtectsPerSecond : kRequiredLookupsPerSecond;
  }

  static std::string_view OperationName(const Run& run) {
    return run.run_name.function_name.starts_with("WRITE/") ? "protect" : "lookup";
  }

  bool failed_ = false;
};

}  // namespace
}  // namespace db::concurrency

int main(int argc, char** argv) {
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) {
    return 1;
  }

  db::concurrency::ThroughputCheckingReporter reporter;
  db::concurrency::RegisterBenchmarks();
  benchmark::RunSpecifiedBenchmarks(&reporter);
  benchmark::Shutdown();
  return reporter.Failed() ? 1 : 0;
}
