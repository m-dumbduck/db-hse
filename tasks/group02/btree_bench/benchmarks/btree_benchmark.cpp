// B-tree benchmark used to rank solutions by a single score; see docs/homeworks/btree-bench.md.
//
// The tree is benchmarked as a secondary index over a heap table: entries are (key, tid) with the
// whole entry as the comparator key. Pages live in a file opened past the OS page cache and are
// accessed through the solution's own buffer pool, so the score is dominated by real device I/O.

#include <sys/resource.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "db/access/btree/btree.h"
#include "db/access/btree/frame_manager.h"
#include "db/common/comparator.h"
#include "db/storage/buffer_pool.h"
#include "db/storage/direct_file.h"
#include "db/storage/file.h"
#include "db/storage/multiplexed_frame_provider.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

ABSL_FLAG(uint64_t, entries, 1'000'000, "Index entries loaded in the first phase; other phases scale with it");
ABSL_FLAG(uint64_t, pool_pages, 64, "Buffer pool size in pages");
ABSL_FLAG(uint64_t, repetitions, 5, "Runs of every phase; the median time is reported");
ABSL_FLAG(uint64_t, seed, 2101, "Workload seed");
ABSL_FLAG(std::string, dir, ".", "Directory for index files; must be on the device being measured");
ABSL_FLAG(std::string, output, "", "Write per-phase results to this file");
ABSL_FLAG(std::string, reference, "",
          "Results file of the reference solution; prints the page I/O metric against it and fails unless it is below 1");
ABSL_FLAG(uint64_t, rss_slack_mib, 8, "Allowed peak RSS growth on top of the buffer pool, MiB");

namespace db {
namespace {

constexpr uint64_t kPageSize = 4096;
constexpr uint64_t kStatusValues = 1000;
constexpr uint64_t kTuplesPerHeapPage = 64;
constexpr uint64_t kSerialVersionStride = uint64_t{1} << 40;
constexpr uint8_t kDeadBit = 0x80;
constexpr uint8_t kMaxVersion = 0x7F;
constexpr size_t kLookupLimit = 10;
constexpr size_t kScanLength = 100;
constexpr double kZipfTheta = 0.99;

enum class KeyKind { kSerial, kEmail, kStatus };

struct IndexSpec {
  const char* name;
  KeyKind kind;
};

constexpr IndexSpec kIndexes[] = {
    {.name = "serial", .kind = KeyKind::kSerial},
    {.name = "email", .kind = KeyKind::kEmail},
    {.name = "status", .kind = KeyKind::kStatus},
};

enum Phase : size_t { kLoad, kLookup, kScan, kOltp, kDelete, kPhaseCount };
constexpr const char* kPhaseNames[kPhaseCount] = {"load", "lookup", "scan", "oltp", "delete"};

uint64_t Mix(uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

// Keys are a pure function of (row id, key version), so the workload only has to remember one byte
// per row instead of a shadow copy of the index, which would not fit into the RSS limit.
Datum MakeKey(KeyKind kind, uint64_t id, uint8_t version) {
  const uint64_t hash = Mix((id << 7) | version);
  switch (kind) {
    case KeyKind::kSerial:
      return DatumStoreInt64(static_cast<int64_t>(version * kSerialVersionStride + id));
    case KeyKind::kEmail: {
      std::string key(8 + hash % 57, 'a');
      uint64_t bits = hash;
      for (size_t i = 0; i < key.size(); ++i) {
        if (i % 8 == 0) {
          bits = Mix(bits);
        }
        key[i] = static_cast<char>('a' + ((bits >> (8 * (i % 8))) & 0xFF) % 26);
      }
      return DatumStoreString(std::move(key));
    }
    case KeyKind::kStatus:
      return DatumStoreInt64(static_cast<int64_t>(hash % kStatusValues));
  }
  throw std::logic_error("unknown key kind");
}

// Same big-endian layout as HeapTable's TupleId, so tids sort in insertion order.
std::string MakeTid(uint64_t id) {
  const uint64_t encoded = ((id / kTuplesPerHeapPage) << 16) | (id % kTuplesPerHeapPage);
  std::string tid(8, '\0');
  for (size_t i = 0; i < tid.size(); ++i) {
    tid[i] = static_cast<char>(encoded >> (8 * (tid.size() - i - 1)));
  }
  return tid;
}

Tuple MakeLowerSeed(Datum key) {
  return Tuple{.values = {std::move(key), DatumStoreString("")}, .is_null = Bitmask(2)};
}

// A NULL tid sorts after every real tid (StringComparator with nulls last).
Tuple MakeUpperSeed(Datum key) {
  Tuple tuple{.values = {std::move(key)}, .is_null = Bitmask(2)};
  tuple.is_null.Set(1, true);
  return tuple;
}

class Digest {
 public:
  void Add(uint64_t value) {
    for (size_t i = 0; i < 8; ++i) {
      AddByte(static_cast<uint8_t>(value >> (8 * i)));
    }
  }

  void Add(const std::string& value) {
    Add(value.size());
    for (char c : value) {
      AddByte(static_cast<uint8_t>(c));
    }
  }

  void Add(const Tuple& tuple) {
    for (size_t column = 0; column < 2; ++column) {
      if (IsNull(tuple, column)) {
        Add(uint64_t{0});
        continue;
      }
      const Datum& datum = GetDatum(tuple, column);
      if (std::holds_alternative<int64_t>(datum)) {
        Add(uint64_t{1});
        Add(static_cast<uint64_t>(std::get<int64_t>(datum)));
      } else {
        Add(uint64_t{2});
        Add(std::get<std::string>(datum));
      }
    }
  }

  uint64_t Value() const { return hash_; }

 private:
  void AddByte(uint8_t byte) { hash_ = (hash_ ^ byte) * 1099511628211ULL; }

  uint64_t hash_ = 14695981039346656037ULL;
};

// YCSB's scrambled Zipfian generator: Zipf-distributed ranks spread over the whole domain, so hot
// items don't cluster in one corner of the tree.
class ScrambledZipf {
 public:
  explicit ScrambledZipf(uint64_t items) : items_(items) {
    for (uint64_t i = 1; i <= items; ++i) {
      zeta_n_ += 1.0 / std::pow(static_cast<double>(i), kZipfTheta);
    }
    const double zeta_2 = 1.0 + 1.0 / std::pow(2.0, kZipfTheta);
    alpha_ = 1.0 / (1.0 - kZipfTheta);
    eta_ = (1.0 - std::pow(2.0 / static_cast<double>(items), 1.0 - kZipfTheta)) / (1.0 - zeta_2 / zeta_n_);
    second_rank_bound_ = 1.0 + std::pow(0.5, kZipfTheta);
  }

  uint64_t Next(std::mt19937_64& random) const {
    const double u = std::uniform_real_distribution<double>(0.0, 1.0)(random);
    const double uz = u * zeta_n_;
    uint64_t rank = 0;
    if (uz >= second_rank_bound_) {
      rank = static_cast<uint64_t>(static_cast<double>(items_) * std::pow(eta_ * u - eta_ + 1.0, alpha_));
    } else if (uz >= 1.0) {
      rank = 1;
    }
    return Mix(std::min(rank, items_ - 1)) % items_;
  }

 private:
  uint64_t items_;
  double zeta_n_ = 0;
  double alpha_ = 0;
  double eta_ = 0;
  double second_rank_bound_ = 0;
};

class CountingFile : public IFile {
 public:
  explicit CountingFile(std::shared_ptr<IFile> file) : file_(std::move(file)) {}

  std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const override {
    ++reads_;
    return file_->Read(offset, bytes);
  }
  void Write(uint64_t offset, const uint8_t* data, uint64_t size) override {
    ++writes_;
    file_->Write(offset, data, size);
  }
  void Truncate(uint64_t size) override { file_->Truncate(size); }
  uint64_t Size() const override { return file_->Size(); }

  uint64_t Reads() const { return reads_; }
  uint64_t Writes() const { return writes_; }

 private:
  std::shared_ptr<IFile> file_;
  mutable std::atomic<uint64_t> reads_ = 0;
  std::atomic<uint64_t> writes_ = 0;
};

struct Store {
  std::shared_ptr<MultiplexedFrameProvider> dispatcher;
  std::shared_ptr<IBufferPool> pool;
  std::shared_ptr<BTreeDiskFrameProvider> frames;
  std::shared_ptr<IBTree> tree;
};

Store OpenStore(const std::shared_ptr<SlicedFile>& file, KeyKind kind, uint64_t pool_pages) {
  Store store;
  store.dispatcher = std::make_shared<MultiplexedFrameProvider>();
  store.pool = MakeBufferPool(store.dispatcher, pool_pages);
  store.frames = std::make_shared<BTreeDiskFrameProvider>(file, store.dispatcher, store.pool, 0);
  const TypeId key_type = kind == KeyKind::kEmail ? type_id::kString : type_id::kInt64;
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{key_type, type_id::kString});
  std::shared_ptr<IDatumComparator> key_comparator;
  if (kind == KeyKind::kEmail) {
    key_comparator = std::make_shared<StringComparator>();
  } else {
    key_comparator = std::make_shared<Int64Comparator>();
  }
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{key_comparator, std::make_shared<StringComparator>(false)});
  store.tree = MakeBTree(store.frames, schema, comparator);
  return store;
}

// Destroying the pool releases its frames, whose destructors write dirty pages back to the file.
void CloseStore(Store& store) {
  store.tree.reset();
  store.frames.reset();
  store.pool.reset();
  store.dispatcher.reset();
}

struct FullScanResult {
  uint64_t digest = 0;
  uint64_t entries = 0;
};

FullScanResult FullScan(IBTree& tree) {
  Digest digest;
  uint64_t entries = 0;
  auto stream = tree.MakeForwardScan(std::nullopt);
  while (std::optional<Tuple> tuple = stream->Next()) {
    digest.Add(*tuple);
    ++entries;
  }
  return {.digest = digest.Value(), .entries = entries};
}

struct Sizes {
  uint64_t entries;
  uint64_t lookups;
  uint64_t scans;
  uint64_t oltp_operations;
  uint64_t delete_phase_lookups;
};

Sizes MakeSizes(uint64_t entries) {
  return {.entries = entries,
          .lookups = std::max<uint64_t>(1, entries / 10),
          .scans = std::max<uint64_t>(1, entries / 100),
          .oltp_operations = std::max<uint64_t>(1, entries / 5),
          .delete_phase_lookups = std::max<uint64_t>(1, entries / 100)};
}

double SecondsSince(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// Reports to stderr each time another 10% of a phase is done, so long runs show that they're alive.
// Steps closer than a second to the previous report are skipped to keep short phases quiet.
class Progress {
 public:
  Progress(std::string label, uint64_t total)
      : label_(std::move(label)),
        total_(std::max<uint64_t>(total, 1)),
        start_(std::chrono::steady_clock::now()),
        last_report_(start_) {}

  void Update(uint64_t done) {
    const uint64_t tenths = done * 10 / total_;
    if (tenths <= reached_tenths_ || tenths >= 10) {
      return;
    }
    reached_tenths_ = tenths;
    if (SecondsSince(last_report_) < 1.0) {
      return;
    }
    last_report_ = std::chrono::steady_clock::now();
    std::cerr << "  " << label_ << ": " << tenths * 10 << "% (" << SecondsSince(start_) << " s)" << std::endl;
  }

 private:
  std::string label_;
  uint64_t total_;
  std::chrono::steady_clock::time_point start_;
  std::chrono::steady_clock::time_point last_report_;
  uint64_t reached_tenths_ = 0;
};

// Generates and applies the operations of one index's run. Every result returned by the tree is fed
// into the digest: correct solutions produce identical digests, which is how results are checked
// against the reference without keeping a shadow copy of the index in memory.
class Workload {
 public:
  Workload(std::string name, KeyKind kind, const Sizes& sizes, uint64_t seed, const ScrambledZipf& row_zipf,
           const ScrambledZipf& status_zipf, std::vector<uint8_t>& versions)
      : name_(std::move(name)),
        kind_(kind),
        sizes_(sizes),
        random_(seed),
        row_zipf_(row_zipf),
        status_zipf_(status_zipf),
        versions_(versions) {}

  void Run(Phase phase, IBTree& tree) {
    tree_ = &tree;
    const std::string label = name_ + "/" + kPhaseNames[phase];
    switch (phase) {
      case kLoad: {
        Progress progress(label, sizes_.entries);
        for (uint64_t id = 0; id < sizes_.entries; ++id) {
          versions_[id] = 0;
          Insert(id);
          ++operations_;
          progress.Update(id + 1);
        }
        next_id_ = sizes_.entries;
        break;
      }
      case kLookup: {
        Progress progress(label, sizes_.lookups);
        for (uint64_t i = 0; i < sizes_.lookups; ++i) {
          Lookup(LookupKey());
          ++operations_;
          progress.Update(i + 1);
        }
        break;
      }
      case kScan: {
        Progress progress(label, sizes_.scans);
        for (uint64_t i = 0; i < sizes_.scans; ++i) {
          if (i % 2 == 0) {
            ForwardScan(RandomKey());
          } else {
            BackwardScan(RandomKey());
          }
          ++operations_;
          progress.Update(i + 1);
        }
        break;
      }
      case kOltp: {
        Progress progress(label, sizes_.oltp_operations);
        for (uint64_t i = 0; i < sizes_.oltp_operations; ++i) {
          RunOltpOperation();
          ++operations_;
          progress.Update(i + 1);
        }
        break;
      }
      case kDelete:
        DeleteMost(label);
        for (uint64_t i = 0; i < sizes_.delete_phase_lookups; ++i) {
          Lookup(LookupKey());
          ++operations_;
        }
        full_scan_ = FullScan(tree);
        ++operations_;
        digest_.Add(full_scan_.digest);
        digest_.Add(full_scan_.entries);
        break;
      case kPhaseCount:
        break;
    }
  }

  uint64_t TakeDigest() {
    uint64_t value = digest_.Value();
    digest_ = Digest();
    return value;
  }

  // Index operations issued in the phase: inserts, deletes, key updates, lookups and scans count as
  // one each, regardless of how many IBTree calls or Next() steps they take.
  uint64_t TakeOperations() { return std::exchange(operations_, 0); }

  const FullScanResult& FinalFullScan() const { return full_scan_; }

 private:
  bool IsAlive(uint64_t id) const { return (versions_[id] & kDeadBit) == 0; }
  uint8_t Version(uint64_t id) const { return versions_[id] & kMaxVersion; }

  Tuple Entry(uint64_t id) const {
    return Tuple{.values = {MakeKey(kind_, id, Version(id)), DatumStoreString(MakeTid(id))}, .is_null = Bitmask(2)};
  }

  void Insert(uint64_t id) { tree_->Insert(Entry(id)); }

  void Remove(uint64_t id) { digest_.Add(static_cast<uint64_t>(tree_->Remove(Entry(id)))); }

  void Delete(uint64_t id) {
    Remove(id);
    versions_[id] |= kDeadBit;
  }

  uint64_t RandomLiveId() {
    while (true) {
      uint64_t id = random_() % next_id_;
      if (IsAlive(id)) {
        return id;
      }
    }
  }

  // Keys of deleted rows are still valid lookup targets: they exercise misses.
  Datum RandomKey() {
    uint64_t id = random_() % next_id_;
    return MakeKey(kind_, id, Version(id));
  }

  Datum LookupKey() {
    if (kind_ == KeyKind::kStatus) {
      return DatumStoreInt64(static_cast<int64_t>(status_zipf_.Next(random_)));
    }
    uint64_t id = row_zipf_.Next(random_);
    return MakeKey(kind_, id, Version(id));
  }

  // WHERE k = key LIMIT kLookupLimit
  void Lookup(const Datum& key) {
    auto stream = tree_->MakeForwardScan(MakeLowerSeed(key));
    uint64_t found = 0;
    while (found < kLookupLimit) {
      std::optional<Tuple> tuple = stream->Next();
      if (!tuple || GetDatum(*tuple, 0) != key) {
        break;
      }
      digest_.Add(*tuple);
      ++found;
    }
    digest_.Add(found);
  }

  void ForwardScan(Datum from) { ReadScan(tree_->MakeForwardScan(MakeLowerSeed(std::move(from)))); }

  // ORDER BY k DESC LIMIT kScanLength, starting at the last entry with key <= `from`.
  void BackwardScan(Datum from) { ReadScan(tree_->MakeBackwardScan(MakeUpperSeed(std::move(from)))); }

  void ReadScan(const std::shared_ptr<IStream<Tuple>>& stream) {
    uint64_t read = 0;
    while (read < kScanLength) {
      std::optional<Tuple> tuple = stream->Next();
      if (!tuple) {
        break;
      }
      digest_.Add(*tuple);
      ++read;
    }
    digest_.Add(read);
  }

  void RunOltpOperation() {
    const uint64_t kind = random_() % 10;
    if (kind < 4) {
      Lookup(LookupKey());
    } else if (kind < 6) {
      versions_[next_id_] = 0;
      Insert(next_id_++);
    } else if (kind < 8) {
      uint64_t id = RandomLiveId();
      if (Version(id) < kMaxVersion) {
        Remove(id);
        ++versions_[id];
        Insert(id);
      }
    } else if (kind < 9) {
      Delete(RandomLiveId());
    } else {
      ForwardScan(RandomKey());
    }
  }

  // Half of the deleted rows are the oldest ones (archiving), the other half is spread at random.
  void DeleteMost(const std::string& label) {
    Progress progress(label + " (deletes)", next_id_);
    const uint64_t oldest = sizes_.entries * 35 / 100;
    for (uint64_t id = 0; id < oldest; ++id) {
      if (IsAlive(id)) {
        Delete(id);
        ++operations_;
      }
      progress.Update(id + 1);
    }
    for (uint64_t id = oldest; id < next_id_; ++id) {
      if (IsAlive(id) && random_() % 100 < 54) {
        Delete(id);
        ++operations_;
      }
      progress.Update(id + 1);
    }
  }

  std::string name_;
  KeyKind kind_;
  Sizes sizes_;
  std::mt19937_64 random_;
  const ScrambledZipf& row_zipf_;
  const ScrambledZipf& status_zipf_;
  std::vector<uint8_t>& versions_;
  IBTree* tree_ = nullptr;
  uint64_t next_id_ = 0;
  uint64_t operations_ = 0;
  Digest digest_;
  FullScanResult full_scan_;
};

double OperationsPerSecond(uint64_t operations, uint64_t nanoseconds) {
  return static_cast<double>(operations) * 1e9 / static_cast<double>(std::max<uint64_t>(nanoseconds, 1));
}

struct PhaseSample {
  uint64_t nanoseconds;
  uint64_t digest;
  uint64_t reads;
  uint64_t writes;
  uint64_t operations;
};

using ResultKey = std::pair<std::string, std::string>;

// `operations` is not written to the results file: it's fixed by the seed and not used for scoring.
struct PhaseResult {
  uint64_t median_nanoseconds;
  uint64_t digest;
  uint64_t reads;
  uint64_t writes;
  uint64_t operations;
};

// Returns an error message if the index doesn't survive being reopened from its file.
std::optional<std::string> RunIndex(const IndexSpec& index, const Sizes& sizes, uint64_t seed, uint64_t pool_pages,
                                    const std::filesystem::path& directory, const ScrambledZipf& row_zipf,
                                    const ScrambledZipf& status_zipf, std::vector<uint8_t>& versions,
                                    std::vector<PhaseSample>& samples) {
  const std::filesystem::path path = directory / (std::string("btree_bench_") + index.name + ".db");
  std::filesystem::remove(path);
  auto counting_file = std::make_shared<CountingFile>(std::make_shared<DirectFile>(path.string()));
  auto file = std::make_shared<SlicedFile>(kPageSize, counting_file);

  Workload workload(index.name, index.kind, sizes, seed, row_zipf, status_zipf, versions);
  Store store = OpenStore(file, index.kind, pool_pages);
  for (size_t phase = 0; phase < kPhaseCount; ++phase) {
    const uint64_t reads_before = counting_file->Reads();
    const uint64_t writes_before = counting_file->Writes();
    const auto start = std::chrono::steady_clock::now();
    workload.Run(static_cast<Phase>(phase), *store.tree);
    if (phase == kDelete) {
      CloseStore(store);
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    samples.push_back(PhaseSample{
        .nanoseconds = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()),
        .digest = workload.TakeDigest(),
        .reads = counting_file->Reads() - reads_before,
        .writes = counting_file->Writes() - writes_before,
        .operations = workload.TakeOperations()});
    const PhaseSample& sample = samples.back();
    std::cerr << "  " << index.name << "/" << kPhaseNames[phase] << " done: " << sample.nanoseconds / 1e6 << " ms, "
              << sample.operations << " ops, " << OperationsPerSecond(sample.operations, sample.nanoseconds)
              << " ops/s, reads " << sample.reads << ", writes " << sample.writes << std::endl;
  }

  std::cerr << "  " << index.name << ": reopening the index to check persistence" << std::endl;
  Store reopened = OpenStore(file, index.kind, pool_pages);
  const FullScanResult after_reopen = FullScan(*reopened.tree);
  CloseStore(reopened);
  std::filesystem::remove(path);

  const FullScanResult& expected = workload.FinalFullScan();
  if (after_reopen.digest != expected.digest || after_reopen.entries != expected.entries) {
    return std::string(index.name) + ": the reopened index differs from its contents before closing (" +
           std::to_string(after_reopen.entries) + " entries instead of " + std::to_string(expected.entries) + ")";
  }
  return std::nullopt;
}

uint64_t PeakRssBytes() {
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
#ifdef __APPLE__
  return static_cast<uint64_t>(usage.ru_maxrss);
#else
  return static_cast<uint64_t>(usage.ru_maxrss) * 1024;
#endif
}

std::map<ResultKey, PhaseResult> ReadResults(const std::string& path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("failed to open results file '" + path + "'");
  }
  std::map<ResultKey, PhaseResult> results;
  std::string index;
  std::string phase;
  PhaseResult result{};
  while (input >> index >> phase >> result.median_nanoseconds >> std::hex >> result.digest >> std::dec >>
         result.reads >> result.writes) {
    results[{index, phase}] = result;
  }
  return results;
}

void WriteResults(const std::string& path, const std::map<ResultKey, PhaseResult>& results) {
  std::ofstream output(path);
  for (const auto& [key, result] : results) {
    output << key.first << ' ' << key.second << ' ' << result.median_nanoseconds << ' ' << std::hex << result.digest
           << std::dec << ' ' << result.reads << ' ' << result.writes << '\n';
  }
}

int Main() {
  const uint64_t entries = absl::GetFlag(FLAGS_entries);
  const uint64_t pool_pages = absl::GetFlag(FLAGS_pool_pages);
  const uint64_t repetitions = absl::GetFlag(FLAGS_repetitions);
  const uint64_t seed = absl::GetFlag(FLAGS_seed);
  if (entries < 100 || pool_pages == 0 || repetitions == 0) {
    std::fprintf(stderr, "--entries must be at least 100, --pool_pages and --repetitions must be positive\n");
    return 1;
  }
  const Sizes sizes = MakeSizes(entries);
  const std::filesystem::path directory = absl::GetFlag(FLAGS_dir);

  const ScrambledZipf row_zipf(entries);
  const ScrambledZipf status_zipf(kStatusValues);
  std::vector<uint8_t> versions(entries + sizes.oltp_operations);
  const uint64_t baseline_rss = PeakRssBytes();

  std::vector<std::string> failures;
  std::map<ResultKey, std::vector<PhaseSample>> samples;
  std::cerr << std::fixed << std::setprecision(1);
  const auto run_start = std::chrono::steady_clock::now();
  for (uint64_t repetition = 0; repetition < repetitions; ++repetition) {
    for (const IndexSpec& index : kIndexes) {
      std::cerr << "[repetition " << repetition + 1 << "/" << repetitions << "] index " << index.name << " ("
                << SecondsSince(run_start) << " s since start)" << std::endl;
      std::vector<PhaseSample> index_samples;
      std::optional<std::string> failure =
          RunIndex(index, sizes, Mix(seed) ^ Mix(static_cast<uint64_t>(index.kind)), pool_pages, directory, row_zipf,
                   status_zipf, versions, index_samples);
      if (failure && repetition == 0) {
        failures.push_back(*failure);
      }
      for (size_t phase = 0; phase < kPhaseCount; ++phase) {
        samples[{index.name, kPhaseNames[phase]}].push_back(index_samples[phase]);
      }
    }
  }

  std::map<ResultKey, PhaseResult> results;
  std::printf("%-8s %-8s %12s %10s %12s %10s %10s  %s\n", "index", "phase", "median_ms", "ops", "ops/s", "reads",
              "writes", "digest");
  for (const IndexSpec& index : kIndexes) {
    for (const char* phase : kPhaseNames) {
      std::vector<PhaseSample>& runs = samples[{index.name, phase}];
      for (const PhaseSample& run : runs) {
        if (run.digest != runs.front().digest) {
          failures.push_back(std::string(index.name) + "/" + phase + ": results differ between repetitions");
          break;
        }
      }
      std::vector<uint64_t> times;
      for (const PhaseSample& run : runs) {
        times.push_back(run.nanoseconds);
      }
      std::sort(times.begin(), times.end());
      const PhaseResult result{.median_nanoseconds = times[times.size() / 2],
                               .digest = runs.front().digest,
                               .reads = runs.back().reads,
                               .writes = runs.back().writes,
                               .operations = runs.front().operations};
      results[{index.name, phase}] = result;
      std::printf("%-8s %-8s %12.2f %10llu %12.0f %10llu %10llu  %016llx\n", index.name, phase,
                  static_cast<double>(result.median_nanoseconds) / 1e6,
                  static_cast<unsigned long long>(result.operations),
                  OperationsPerSecond(result.operations, result.median_nanoseconds),
                  static_cast<unsigned long long>(result.reads), static_cast<unsigned long long>(result.writes),
                  static_cast<unsigned long long>(result.digest));
    }
  }

  const uint64_t rss_growth = PeakRssBytes() - baseline_rss;
  const uint64_t rss_limit = pool_pages * kPageSize + absl::GetFlag(FLAGS_rss_slack_mib) * 1024 * 1024;
  std::printf("peak RSS growth: %.1f MiB (limit %.1f MiB)\n", static_cast<double>(rss_growth) / (1024 * 1024),
              static_cast<double>(rss_limit) / (1024 * 1024));
  if (rss_growth > rss_limit) {
    failures.push_back("peak RSS growth exceeds the limit: pages must live in the file, not in process memory");
  }

  if (const std::string output = absl::GetFlag(FLAGS_output); !output.empty()) {
    WriteResults(output, results);
  }

  if (const std::string reference_path = absl::GetFlag(FLAGS_reference); !reference_path.empty()) {
    const std::map<ResultKey, PhaseResult> reference = ReadResults(reference_path);
    double log_sum = 0;
    for (const auto& [key, result] : results) {
      auto it = reference.find(key);
      if (it == reference.end()) {
        failures.push_back(key.first + "/" + key.second + ": missing from the reference results");
        continue;
      }
      if (it->second.digest != result.digest) {
        failures.push_back(key.first + "/" + key.second + ": results differ from the reference");
        continue;
      }
      // Page I/O, not time: it is deterministic and dominates time on the grading machine.
      log_sum += std::log(static_cast<double>(result.reads + result.writes + 1) /
                          static_cast<double>(it->second.reads + it->second.writes + 1));
    }
    if (failures.empty()) {
      const double metric = std::exp(log_sum / static_cast<double>(results.size()));
      std::printf("metric: %.6f\n", metric);
      if (!(metric < 1.0)) {
        failures.push_back("page I/O metric " + std::to_string(metric) +
                           " does not beat the reference solution (must be below 1)");
      }
    }
  }

  for (const std::string& failure : failures) {
    std::fprintf(stderr, "FAILED: %s\n", failure.c_str());
  }
  return failures.empty() ? 0 : 1;
}

}  // namespace
}  // namespace db

int main(int argc, char** argv) {
  absl::ParseCommandLine(argc, argv);
  try {
    return db::Main();
  } catch (const std::exception& error) {
    std::fprintf(stderr, "FAILED: %s\n", error.what());
    return 1;
  }
}
