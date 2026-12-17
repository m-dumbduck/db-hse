#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "benchmark/benchmark.h"
#include "benchmarks/columnar_benchmark_utils.h"
#include "db/access/columnar/adaptive_compressor.h"
#include "db/access/columnar/column.h"
#include "db/access/columnar/pax.h"
#include "db/storage/file.h"
#include "db/storage/memory_file.h"

namespace db {
namespace {

constexpr size_t kColumnCount = 5;
constexpr size_t kRowGroupCount = 10;

class TrackingFile final : public IFile {
 public:
  explicit TrackingFile(std::shared_ptr<IFile> file) : file_(std::move(file)) {}

  std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const override {
    bytes_read_ += bytes;
    return file_->Read(offset, bytes);
  }

  void Write(uint64_t offset, const uint8_t* data, uint64_t size) override { file_->Write(offset, data, size); }

  void Truncate(uint64_t size) override { file_->Truncate(size); }

  uint64_t Size() const override { return file_->Size(); }

  uint64_t BytesRead() const { return bytes_read_; }
  void ResetBytesRead() { bytes_read_ = 0; }

 private:
  std::shared_ptr<IFile> file_;
  mutable uint64_t bytes_read_ = 0;
};

using RowGroup = std::vector<I64Column>;

std::vector<RowGroup> MakeRowGroups(size_t total_rows) {
  const size_t rows_per_group = total_rows / kRowGroupCount;
  std::vector<RowGroup> row_groups(kRowGroupCount, RowGroup(kColumnCount));
  for (size_t group = 0; group < kRowGroupCount; ++group) {
    row_groups[group][0] = columnar_benchmark::MakeColumn(rows_per_group, columnar_benchmark::Distribution::kRepeated);
    row_groups[group][1] =
        columnar_benchmark::MakeColumn(rows_per_group, columnar_benchmark::Distribution::kLowCardinality);
    row_groups[group][2] =
        columnar_benchmark::MakeColumn(rows_per_group, columnar_benchmark::Distribution::kNarrowRange);
    row_groups[group][3] = columnar_benchmark::MakeColumn(rows_per_group, columnar_benchmark::Distribution::kMonotonic);
    row_groups[group][4] = columnar_benchmark::MakeColumn(rows_per_group, columnar_benchmark::Distribution::kRandom);
    for (auto& column : row_groups[group]) {
      for (auto& value : column) {
        value += static_cast<int64_t>(group * rows_per_group);
      }
    }
  }
  return row_groups;
}

void WriteFile(const std::shared_ptr<IFile>& file, const std::vector<RowGroup>& row_groups) {
  auto writer = MakePaxFileWriter(file, MakeAdaptiveCompressor());
  for (const auto& columns : row_groups) {
    writer->WriteRowGroup(columns);
  }
  writer->Finalize();
}

void Write(benchmark::State& state) {
  const auto total_rows = static_cast<size_t>(state.range(0));
  const auto row_groups = MakeRowGroups(total_rows);
  uint64_t total_file_bytes = 0;

  for (auto _ : state) {
    state.PauseTiming();
    auto file = std::make_shared<MemoryFile>();
    state.ResumeTiming();

    WriteFile(file, row_groups);
    total_file_bytes += file->Size();
    benchmark::ClobberMemory();
  }

  const auto raw_bytes = static_cast<double>(state.iterations() * total_rows * kColumnCount * sizeof(int64_t));
  state.counters["compression_ratio"] = static_cast<double>(total_file_bytes) / raw_bytes;
  columnar_benchmark::ReportValuesPerSecond(state, total_rows * kColumnCount);
}

struct ReadFixture {
  std::shared_ptr<TrackingFile> file;
  std::shared_ptr<IPaxFileReader> reader;
};

ReadFixture MakeReadFixture(size_t total_rows) {
  auto file = std::make_shared<TrackingFile>(std::make_shared<MemoryFile>());
  WriteFile(file, MakeRowGroups(total_rows));
  file->ResetBytesRead();
  auto reader = MakePaxFileReader(file, MakeAdaptiveCompressor());
  file->ResetBytesRead();
  return {.file = file, .reader = std::move(reader)};
}

void ReadAllColumns(benchmark::State& state) {
  const auto total_rows = static_cast<size_t>(state.range(0));
  auto fixture = MakeReadFixture(total_rows);

  for (auto _ : state) {
    for (size_t group = 0; group < kRowGroupCount; ++group) {
      for (size_t column = 0; column < kColumnCount; ++column) {
        benchmark::DoNotOptimize(fixture.reader->ReadColumn(group, column));
      }
    }
  }

  state.counters["storage_bytes/value"] = static_cast<double>(fixture.file->BytesRead()) /
                                          static_cast<double>(state.iterations() * total_rows * kColumnCount);
  columnar_benchmark::ReportValuesPerSecond(state, total_rows * kColumnCount);
}

void ReadProjectedColumn(benchmark::State& state) {
  const auto total_rows = static_cast<size_t>(state.range(0));
  auto fixture = MakeReadFixture(total_rows);

  for (auto _ : state) {
    for (size_t group = 0; group < kRowGroupCount; ++group) {
      benchmark::DoNotOptimize(fixture.reader->ReadColumn(group, 2));
    }
  }

  state.counters["file_fraction_read"] =
      static_cast<double>(fixture.file->BytesRead()) / static_cast<double>(state.iterations() * fixture.file->Size());
  state.counters["storage_bytes/value"] =
      static_cast<double>(fixture.file->BytesRead()) / static_cast<double>(state.iterations() * total_rows);
  columnar_benchmark::ReportValuesPerSecond(state, total_rows);
}

void ReadMetadata(benchmark::State& state) {
  const auto total_rows = static_cast<size_t>(state.range(0));
  auto fixture = MakeReadFixture(total_rows);

  for (auto _ : state) {
    const auto& metadata = fixture.reader->GetFileMetadata();
    for (size_t group = 0; group < kRowGroupCount; ++group) {
      const auto& row_group = metadata.row_groups.at(group);
      for (size_t column = 0; column < kColumnCount; ++column) {
        auto stats = row_group.columns.at(column);
        benchmark::DoNotOptimize(stats);
      }
    }
  }

  state.counters["storage_bytes/op"] =
      benchmark::Counter(static_cast<double>(fixture.file->BytesRead()), benchmark::Counter::kAvgIterations);
}

}  // namespace

void RegisterPaxBenchmarks(int64_t value_count) {
  const int64_t row_count = std::max<int64_t>(kRowGroupCount, value_count);
  benchmark::RegisterBenchmark("Write", Write)->Arg(row_count);
  benchmark::RegisterBenchmark("ReadAllColumns", ReadAllColumns)->Arg(row_count);
  benchmark::RegisterBenchmark("ReadProjectedColumn", ReadProjectedColumn)->Arg(row_count);
  benchmark::RegisterBenchmark("ReadMetadata", ReadMetadata)->Arg(row_count);
}

}  // namespace db

int main(int argc, char** argv) { return RunColumnarBenchmarks(argc, argv, db::RegisterPaxBenchmarks); }
