#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/access/columnar/column.h"
#include "db/access/columnar/pax.h"
#include "db/storage/memory_file.h"

namespace db {
namespace {

TEST(PAX, SingleRowGroup) {
  auto file = std::make_shared<MemoryFile>();
  {
    auto writer = MakePaxFileWriter(file);
    writer->WriteRowGroup({I64Column{10, 20, 30, 40}, I64Column{1, 2, 3, 4}});
    writer->Finalize();

    EXPECT_GT(file->Size(), 0u);
  }

  auto reader = MakePaxFileReader(file);
  EXPECT_EQ(reader->ReadColumn(0, 0), (I64Column{10, 20, 30, 40}));
  EXPECT_EQ(reader->ReadColumn(0, 1), (I64Column{1, 2, 3, 4}));
}

TEST(PAX, SingleRowGroupFileMetadata) {
  auto file = std::make_shared<MemoryFile>();
  {
    auto writer = MakePaxFileWriter(file);
    writer->WriteRowGroup({I64Column{10, 20, 30, 40}, I64Column{1, 2, 3, 4}});
    writer->Finalize();

    EXPECT_GT(file->Size(), 0u);
  }

  auto reader = MakePaxFileReader(file);
  const auto& meta = reader->GetFileMetadata();
  EXPECT_EQ(meta.row_groups.size(), 1u);
  EXPECT_EQ(meta.columns.size(), 2u);
  EXPECT_EQ(meta.row_count, 4u);
}

TEST(PAX, SingleRowGroupRowGroupMetadata) {
  auto file = std::make_shared<MemoryFile>();
  {
    auto writer = MakePaxFileWriter(file);
    writer->WriteRowGroup({I64Column{10, 20, 30, 40}, I64Column{1, 2, 3, 4}});
    writer->Finalize();

    EXPECT_GT(file->Size(), 0u);
  }

  auto reader = MakePaxFileReader(file);
  const auto& rg_meta = reader->GetFileMetadata().row_groups.at(0);
  EXPECT_EQ(rg_meta.row_count, 4u);
  EXPECT_EQ(rg_meta.columns.size(), 2u);

  auto c1_meta = rg_meta.columns.at(0);
  auto c2_meta = rg_meta.columns.at(1);
  EXPECT_EQ(c1_meta.min_value, 10);
  EXPECT_EQ(c1_meta.max_value, 40);
  EXPECT_EQ(c2_meta.min_value, 1);
  EXPECT_EQ(c2_meta.max_value, 4);
}

TEST(PAX, FileMetadataMultipleRowGroups) {
  auto file = std::make_shared<MemoryFile>();
  {
    auto writer = MakePaxFileWriter(file);
    writer->WriteRowGroup({I64Column{5, 6, 7}, I64Column{50, 60, 70}});
    writer->WriteRowGroup({I64Column{-1, -2}, I64Column{100, 200}});
    writer->Finalize();
  }

  auto reader = MakePaxFileReader(file);
  const auto& meta = reader->GetFileMetadata();
  EXPECT_EQ(meta.row_groups.size(), 2u);
  EXPECT_EQ(meta.columns.size(), 2u);
  EXPECT_EQ(meta.row_count, 5u);
  EXPECT_EQ(meta.columns.at(0).min_value, -2);
  EXPECT_EQ(meta.columns.at(0).max_value, 7);
  EXPECT_EQ(meta.columns.at(1).min_value, 50);
  EXPECT_EQ(meta.columns.at(1).max_value, 200);
}

TEST(PAX, EmptyFileMetadata) {
  auto file = std::make_shared<MemoryFile>();
  auto writer = MakePaxFileWriter(file);
  writer->Finalize();

  auto reader = MakePaxFileReader(file);
  const auto& metadata = reader->GetFileMetadata();
  EXPECT_EQ(metadata.row_count, 0u);
  EXPECT_TRUE(metadata.columns.empty());
  EXPECT_TRUE(metadata.row_groups.empty());
}

TEST(PAX, RejectsInconsistentRowGroups) {
  auto file = std::make_shared<MemoryFile>();
  auto writer = MakePaxFileWriter(file);
  EXPECT_THROW(writer->WriteRowGroup({I64Column{}, I64Column{1}}), std::runtime_error);
  writer->WriteRowGroup({I64Column{1, 2}, I64Column{10, 20}});
  EXPECT_THROW(writer->WriteRowGroup({I64Column{3}}), std::runtime_error);
  EXPECT_THROW(writer->WriteRowGroup({I64Column{3}, I64Column{30, 40}}), std::runtime_error);
  writer->WriteRowGroup({I64Column{3}, I64Column{30}});
  writer->Finalize();

  auto reader = MakePaxFileReader(file);
  EXPECT_EQ(reader->GetFileMetadata().row_groups.size(), 2u);
  EXPECT_EQ(reader->GetFileMetadata().row_count, 3u);
  EXPECT_EQ(reader->ReadColumn(1, 1), (I64Column{30}));
}

TEST(PAX, FinalizedWriterRejectsRowGroups) {
  auto file = std::make_shared<MemoryFile>();
  auto writer = MakePaxFileWriter(file);
  writer->WriteRowGroup({I64Column{1}});
  writer->Finalize();
  EXPECT_THROW(writer->WriteRowGroup({I64Column{2}}), std::logic_error);

  auto reader = MakePaxFileReader(file);
  EXPECT_EQ(reader->GetFileMetadata().row_groups.size(), 1u);
  EXPECT_EQ(reader->ReadColumn(0, 0), (I64Column{1}));
}

TEST(PAX, MetadataMultipleRowGroups) {
  auto file = std::make_shared<MemoryFile>();
  {
    auto writer = MakePaxFileWriter(file);
    writer->WriteRowGroup({I64Column{5, 6, 7}, I64Column{50, 60, 70}});
    writer->WriteRowGroup({I64Column{-1, -2}, I64Column{100, 200}});
    writer->Finalize();
  }

  auto reader = MakePaxFileReader(file);

  {
    const auto& rgm = reader->GetFileMetadata().row_groups.at(0);
    EXPECT_EQ(rgm.row_count, 3u);
    EXPECT_EQ(rgm.columns.size(), 2u);
    EXPECT_EQ(rgm.columns.at(0).min_value, 5);
    EXPECT_EQ(rgm.columns.at(0).max_value, 7);
    EXPECT_EQ(rgm.columns.at(1).min_value, 50);
    EXPECT_EQ(rgm.columns.at(1).max_value, 70);
  }
  {
    const auto& rgm = reader->GetFileMetadata().row_groups.at(1);
    EXPECT_EQ(rgm.row_count, 2u);
    EXPECT_EQ(rgm.columns.size(), 2u);
    EXPECT_EQ(rgm.columns.at(0).min_value, -2);
    EXPECT_EQ(rgm.columns.at(0).max_value, -1);
    EXPECT_EQ(rgm.columns.at(1).min_value, 100);
    EXPECT_EQ(rgm.columns.at(1).max_value, 200);
  }
}

TEST(PAX, ReadColumnsRowGroup0) {
  auto file = std::make_shared<MemoryFile>();
  {
    auto writer = MakePaxFileWriter(file);
    writer->WriteRowGroup({I64Column{5, 6, 7}, I64Column{50, 60, 70}});
    writer->WriteRowGroup({I64Column{-1, -2}, I64Column{100, 200}});
    writer->Finalize();
  }

  auto reader = MakePaxFileReader(file);
  {
    EXPECT_EQ(reader->ReadColumn(0, 0), (I64Column{5, 6, 7}));
    EXPECT_EQ(reader->ReadColumn(0, 1), (I64Column{50, 60, 70}));
  }
  {
    EXPECT_EQ(reader->ReadColumn(1, 0), (I64Column{-1, -2}));
    EXPECT_EQ(reader->ReadColumn(1, 1), (I64Column{100, 200}));
  }
}

class TrackingFile : public db::IFile {
 public:
  explicit TrackingFile(std::shared_ptr<db::IFile> inner) : inner_(std::move(inner)) {}

  std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const override {
    reads.emplace_back(offset, bytes);
    return inner_->Read(offset, bytes);
  }

  void Write(uint64_t offset, const uint8_t* data, uint64_t size) override {
    writes.emplace_back(offset, size);
    inner_->Write(offset, data, size);
  }

  void Truncate(uint64_t size) override { inner_->Truncate(size); }

  uint64_t Size() const override { return inner_->Size(); }

  uint64_t TotalReadBytes() const {
    uint64_t total = 0;
    for (const auto& [_, len] : reads) {
      total += len;
    }
    return total;
  }

  uint64_t ReadByteRange() const {
    if (reads.empty()) {
      return 0;
    }
    uint64_t min_pos = std::numeric_limits<uint64_t>::max();
    uint64_t max_pos = std::numeric_limits<uint64_t>::min();
    for (const auto& [pos, _] : reads) {
      min_pos = std::min(min_pos, pos);
      max_pos = std::max(max_pos, pos);
    }
    return max_pos - min_pos;
  }

  mutable std::vector<std::pair<uint64_t, uint64_t>> reads;
  mutable std::vector<std::pair<uint64_t, uint64_t>> writes;

 private:
  std::shared_ptr<db::IFile> inner_;
};

std::vector<I64Column> GenerateRandomColumns(int num_columns, int num_rows, std::mt19937& rng) {
  std::vector<I64Column> cols;
  cols.reserve(num_columns);
  for (int i = 0; i < num_columns; ++i) {
    I64Column col;
    col.reserve(num_rows);
    for (int j = 0; j < num_rows; ++j) {
      col.push_back(rng());
    }
    cols.emplace_back(std::move(col));
  }
  return cols;
}

void WritePaxFile(std::shared_ptr<db::IFile> file, const std::vector<I64Column>& cols) {
  auto writer = MakePaxFileWriter(file);
  writer->WriteRowGroup(cols);
  writer->Finalize();
}

TEST(PAX, Projection) {
  auto file = std::make_shared<TrackingFile>(std::make_shared<MemoryFile>());

  constexpr int kNumColumns = 10;
  constexpr int kNumRows = 100'000;
  std::mt19937 rnd(2101);

  std::vector<I64Column> cols = GenerateRandomColumns(kNumColumns, kNumRows, rnd);
  WritePaxFile(file, cols);

  file->reads.clear();
  file->writes.clear();

  std::vector<int> columns_to_read = {0, 2, 5, 6, 9};
  auto reader = MakePaxFileReader(file);
  for (int i : columns_to_read) {
    EXPECT_EQ(reader->ReadColumn(0, i), cols[i]);
  }

  uint64_t total_read_bytes = file->TotalReadBytes();
  uint64_t total_file_bytes = file->Size();

  constexpr double kFactor = 1.2;
  EXPECT_LT(total_read_bytes, kFactor * total_file_bytes / kNumColumns * columns_to_read.size());
}

TEST(PAX, MetadataFilteringIsEfficient) {
  auto file = std::make_shared<TrackingFile>(std::make_shared<MemoryFile>());

  constexpr int kNumColumns = 10;
  constexpr int kNumRows = 10'000;
  std::mt19937 rnd(2101);

  std::vector<I64Column> cols = GenerateRandomColumns(kNumColumns, kNumRows, rnd);
  WritePaxFile(file, cols);

  file->reads.clear();
  file->writes.clear();

  auto reader = MakePaxFileReader(file);
  const auto& meta = reader->GetFileMetadata();

  for (int i = 0; i < kNumColumns; ++i) {
    int64_t min_value = meta.columns.at(i).min_value;
    int64_t max_value = meta.columns.at(i).max_value;

    int64_t expected_min_value = *std::min_element(cols[i].begin(), cols[i].end());
    int64_t expected_max_value = *std::max_element(cols[i].begin(), cols[i].end());

    EXPECT_EQ(min_value, expected_min_value);
    EXPECT_EQ(max_value, expected_max_value);
  }

  EXPECT_LT(file->ReadByteRange(), 1000);
}

TEST(PAX, ProjectionAndRowGroupSelection) {
  auto file = std::make_shared<TrackingFile>(std::make_shared<MemoryFile>());

  constexpr int kNumRowGroups = 3;
  constexpr int kNumColumns = 6;
  constexpr int kRowsPerGroup = 10'000;
  std::mt19937 rnd(2101);

  std::vector<int> columns_to_read = {1, 3, 5};
  std::vector<I64Column> expected_cols;
  {
    auto writer = MakePaxFileWriter(file);
    for (int rg_i = 0; rg_i < kNumRowGroups; ++rg_i) {
      std::vector<I64Column> columns;
      for (int col_i = 0; col_i < kNumColumns; ++col_i) {
        I64Column col;
        col.reserve(kRowsPerGroup);
        for (int r = 0; r < kRowsPerGroup; ++r) {
          col.push_back(rnd());
        }
        // we will read and test only columns 1, 3, 5 from the second row group
        if (rg_i == 1 && std::find(columns_to_read.begin(), columns_to_read.end(), col_i) != columns_to_read.end()) {
          expected_cols.push_back(col);
        }
        columns.push_back(std::move(col));
      }
      writer->WriteRowGroup(columns);
    }
    writer->Finalize();
  }

  file->reads.clear();
  file->writes.clear();

  {
    auto reader = MakePaxFileReader(file);

    I64Column out1 = reader->ReadColumn(1, 1);
    I64Column out2 = reader->ReadColumn(1, 3);
    I64Column out3 = reader->ReadColumn(1, 5);

    EXPECT_EQ(out1, expected_cols[0]);
    EXPECT_EQ(out2, expected_cols[1]);
    EXPECT_EQ(out3, expected_cols[2]);
  }

  const uint64_t total_read_bytes = file->TotalReadBytes();
  const uint64_t total_file_bytes = file->Size();
  constexpr double kFactor = 1.2;

  EXPECT_LT(total_read_bytes, kFactor * total_file_bytes / kNumColumns * columns_to_read.size() / kNumRowGroups);
}

I64Column GenRleColumn(int row_group, int rows) {
  I64Column col;
  col.reserve(rows);
  int run = (row_group == 0 ? 128 : 97);
  for (int i = 0; i < rows; ++i) {
    col.push_back(i / run);
  }
  return col;
}

I64Column GenDictionaryColumn(int rows) {
  I64Column dict = {10, 20, 30, 40, 50};
  I64Column col;
  col.reserve(rows);
  for (int i = 0; i < rows; ++i) {
    col.push_back(dict[static_cast<size_t>(i % dict.size())]);
  }
  return col;
}

I64Column GenNarrowRangeColumn(int row_group, int rows) {
  I64Column col;
  col.reserve(rows);
  int64_t base = row_group == 0 ? 1000000 : 2000000;
  for (int i = 0; i < rows; ++i) {
    col.push_back(base + (i % 16));
  }
  return col;
}

I64Column GenMonotonicColumn(int row_group, int rows) {
  I64Column col;
  col.reserve(rows);
  int64_t start = row_group == 0 ? 42 : 4242;
  int64_t step = row_group == 0 ? 3 : 5;
  int64_t v = start;
  for (int i = 0; i < rows; ++i, v += step) {
    col.push_back(v);
  }
  return col;
}

I64Column GenRandom32Column(std::mt19937_64& rng, int rows) {
  I64Column col;
  col.reserve(rows);
  for (int i = 0; i < rows; ++i) {
    uint32_t x = static_cast<uint32_t>(rng());
    col.push_back(static_cast<int64_t>(x));
  }
  return col;
}

I64Column GenLarge64Column(int row_group, int rows) {
  I64Column col;
  col.reserve(rows);
  int64_t shift = row_group == 0 ? 33 : 34;
  for (int i = 0; i < rows; ++i) {
    col.push_back((1LL << shift) + i);
  }
  return col;
}

TEST(PAX, MixedDistributionsRoundTrip) {
  auto file = std::make_shared<MemoryFile>();

  constexpr int kNumRowGroups = 2;
  constexpr int kRowsPerGroup = 20000;
  std::mt19937_64 rng(2101);

  {
    auto writer = MakePaxFileWriter(file);
    for (int rg = 0; rg < kNumRowGroups; ++rg) {
      writer->WriteRowGroup({GenRleColumn(rg, kRowsPerGroup), GenDictionaryColumn(kRowsPerGroup),
                             GenNarrowRangeColumn(rg, kRowsPerGroup), GenMonotonicColumn(rg, kRowsPerGroup),
                             GenRandom32Column(rng, kRowsPerGroup), GenLarge64Column(rg, kRowsPerGroup)});
    }
    writer->Finalize();
  }

  {
    auto reader = MakePaxFileReader(file);
    std::mt19937_64 rng_verify(2101);

    for (int rg = 0; rg < kNumRowGroups; ++rg) {
      EXPECT_EQ(reader->ReadColumn(rg, 0), GenRleColumn(rg, kRowsPerGroup));
      EXPECT_EQ(reader->ReadColumn(rg, 1), GenDictionaryColumn(kRowsPerGroup));
      EXPECT_EQ(reader->ReadColumn(rg, 2), GenNarrowRangeColumn(rg, kRowsPerGroup));
      EXPECT_EQ(reader->ReadColumn(rg, 3), GenMonotonicColumn(rg, kRowsPerGroup));
      EXPECT_EQ(reader->ReadColumn(rg, 4), GenRandom32Column(rng_verify, kRowsPerGroup));
      EXPECT_EQ(reader->ReadColumn(rg, 5), GenLarge64Column(rg, kRowsPerGroup));
    }
  }
}

}  // namespace
}  // namespace db
