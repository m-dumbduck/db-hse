#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <string_view>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "benchmark/benchmark.h"
#include "db/storage/buffer_pool.h"
#include "db/storage/frame.h"

namespace db {
namespace {

constexpr int64_t kPagesPerScaleFactor = 1000;
constexpr uint32_t kPageSize = 4096;
constexpr uint32_t kRandomSeed = 2101;
constexpr size_t kHistorySize = 3;

class BenchmarkFrame : public IFrame {
 public:
  BenchmarkFrame() : data_(kPageSize) {}

  uint8_t* Data() override { return data_.data(); }
  uint64_t Size() override { return data_.size(); }
  void MarkDirty() override {}

 private:
  std::vector<uint8_t> data_;
};

class BenchmarkFrameProvider : public IFrameProvider {
 public:
  explicit BenchmarkFrameProvider(size_t page_count) {
    frames_.reserve(page_count);
    for (size_t page = 0; page < page_count; ++page) {
      frames_.push_back(std::make_shared<BenchmarkFrame>());
    }
  }

  std::shared_ptr<IFrame> GetFrame(FrameId id) override {
    ++read_count_;
    return frames_.at(id.page_id);
  }

  uint64_t ReadCount() const { return read_count_; }

 private:
  uint64_t read_count_ = 0;
  std::vector<std::shared_ptr<BenchmarkFrame>> frames_;
};

struct BufferPoolFixture {
  std::shared_ptr<BenchmarkFrameProvider> frame_provider;
  std::shared_ptr<IBufferPool> buffer_pool;
};

BufferPoolFixture MakeBufferPoolFixture(size_t page_count, size_t buffer_pool_size) {
  auto frame_provider = std::make_shared<BenchmarkFrameProvider>(page_count);
  return {.frame_provider = frame_provider, .buffer_pool = MakeBufferPool(frame_provider, buffer_pool_size)};
}

FrameId MakeFrameId(size_t page_id) { return FrameId{.table_id = 0, .page_id = page_id}; }

std::vector<size_t> MakeShuffledPageIds(size_t page_count) {
  std::vector<size_t> page_ids(page_count);
  std::iota(page_ids.begin(), page_ids.end(), 0);
  std::mt19937 random(kRandomSeed);
  std::shuffle(page_ids.begin(), page_ids.end(), random);
  return page_ids;
}

void ReportPagesPerSecond(benchmark::State& state, size_t pages_per_iteration) {
  const auto processed_pages = static_cast<double>(state.iterations()) * static_cast<double>(pages_per_iteration);
  state.counters["pages_per_second"] = benchmark::Counter(processed_pages, benchmark::Counter::kIsRate);
}

void RandomHit(benchmark::State& state) {
  const auto page_count = static_cast<size_t>(state.range(0));
  auto fixture = MakeBufferPoolFixture(page_count, page_count);
  const auto page_ids = MakeShuffledPageIds(page_count);

  for (size_t page_id : page_ids) {
    fixture.buffer_pool->GetFrame(MakeFrameId(page_id));
  }
  const uint64_t initial_reads = fixture.frame_provider->ReadCount();
  size_t query = 0;

  for (auto _ : state) {
    auto frame = fixture.buffer_pool->GetFrame(MakeFrameId(page_ids[query++ % page_count]));
    benchmark::DoNotOptimize(frame);
  }

  const auto reads = fixture.frame_provider->ReadCount() - initial_reads;
  state.counters["backing_reads/op"] =
      benchmark::Counter(static_cast<double>(reads), benchmark::Counter::kAvgIterations);
  ReportPagesPerSecond(state, 1);
}

void SequentialMiss(benchmark::State& state) {
  const auto page_count = static_cast<size_t>(state.range(0));
  const size_t buffer_pool_size = std::max<size_t>(1, page_count / 10);
  auto fixture = MakeBufferPoolFixture(page_count, buffer_pool_size);
  const uint64_t initial_reads = fixture.frame_provider->ReadCount();
  size_t query = 0;

  for (auto _ : state) {
    auto frame = fixture.buffer_pool->GetFrame(MakeFrameId(query++ % page_count));
    benchmark::DoNotOptimize(frame);
  }

  const auto reads = fixture.frame_provider->ReadCount() - initial_reads;
  state.counters["backing_reads/op"] =
      benchmark::Counter(static_cast<double>(reads), benchmark::Counter::kAvgIterations);
  ReportPagesPerSecond(state, 1);
}

void ScanWithHotSet(benchmark::State& state) {
  const auto page_count = static_cast<size_t>(state.range(0));
  const size_t buffer_pool_size = std::max<size_t>(2, page_count / 10);
  const size_t hot_page_count = std::max<size_t>(1, buffer_pool_size / 10);
  auto fixture = MakeBufferPoolFixture(page_count, buffer_pool_size);

  for (size_t access = 0; access < kHistorySize; ++access) {
    for (size_t page_id = 0; page_id < hot_page_count; ++page_id) {
      fixture.buffer_pool->GetFrame(MakeFrameId(page_id));
    }
  }

  const uint64_t initial_reads = fixture.frame_provider->ReadCount();
  uint64_t hot_reads = 0;
  for (auto _ : state) {
    for (size_t page_id = hot_page_count; page_id < page_count; ++page_id) {
      auto frame = fixture.buffer_pool->GetFrame(MakeFrameId(page_id));
      benchmark::DoNotOptimize(frame);
    }

    const uint64_t reads_before_hot_set = fixture.frame_provider->ReadCount();
    for (size_t page_id = 0; page_id < hot_page_count; ++page_id) {
      auto frame = fixture.buffer_pool->GetFrame(MakeFrameId(page_id));
      benchmark::DoNotOptimize(frame);
    }
    hot_reads += fixture.frame_provider->ReadCount() - reads_before_hot_set;
  }

  const auto reads = fixture.frame_provider->ReadCount() - initial_reads;
  const auto pages_per_iteration = page_count;
  state.counters["backing_reads/page"] =
      static_cast<double>(reads) / static_cast<double>(state.iterations() * pages_per_iteration);
  state.counters["hot_hit_rate"] =
      1.0 - static_cast<double>(hot_reads) / static_cast<double>(state.iterations() * hot_page_count);
  ReportPagesPerSecond(state, pages_per_iteration);
}

}  // namespace

void RegisterBufferPoolBenchmarks(int64_t scale_factor) {
  const int64_t page_count = scale_factor * kPagesPerScaleFactor;
  benchmark::RegisterBenchmark("RandomHit", RandomHit)->Arg(page_count);
  benchmark::RegisterBenchmark("SequentialMiss", SequentialMiss)->Arg(page_count);
  benchmark::RegisterBenchmark("ScanWithHotSet", ScanWithHotSet)->Arg(page_count);
}

}  // namespace db

ABSL_FLAG(int64_t, scale_factor, 1, "Benchmark scale factor; one scale factor equals 1000 pages");

int main(int argc, char** argv) {
  const std::vector<char*> original_arguments(argv, argv + argc);
  std::vector<char*> positional_arguments;
  std::vector<absl::UnrecognizedFlag> unrecognized_flags;
  absl::ParseAbseilFlagsOnly(argc, argv, positional_arguments, unrecognized_flags);

  std::vector<char*> benchmark_arguments;
  benchmark_arguments.reserve(original_arguments.size());
  benchmark_arguments.push_back(original_arguments.front());
  for (size_t index = 1; index < original_arguments.size(); ++index) {
    const std::string_view argument(original_arguments[index]);
    if (argument.starts_with("--scale_factor=")) {
      continue;
    }
    if (argument == "--scale_factor") {
      ++index;
      continue;
    }
    benchmark_arguments.push_back(original_arguments[index]);
  }
  int benchmark_argc = static_cast<int>(benchmark_arguments.size());

  benchmark::Initialize(&benchmark_argc, benchmark_arguments.data());
  if (benchmark::ReportUnrecognizedArguments(benchmark_argc, benchmark_arguments.data())) {
    return 1;
  }

  const int64_t scale_factor = absl::GetFlag(FLAGS_scale_factor);
  if (scale_factor <= 0 || scale_factor > std::numeric_limits<int64_t>::max() / db::kPagesPerScaleFactor) {
    std::fprintf(stderr, "--scale_factor must be a positive integer\n");
    return 1;
  }

  db::RegisterBufferPoolBenchmarks(scale_factor);
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
