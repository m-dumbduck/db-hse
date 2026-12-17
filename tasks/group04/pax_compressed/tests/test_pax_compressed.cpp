#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "db/access/columnar/adaptive_compressor.h"
#include "db/access/columnar/pax.h"
#include "db/storage/memory_file.h"

namespace db {
namespace {

static size_t SizeOfCompressedData(const ICompressor::CompressedData& cd) {
  size_t bytes = 0;
  for (const auto& b : cd.byte_columns) {
    bytes += b.size();
  }
  for (const auto& c : cd.int64_columns) {
    bytes += c.size() * sizeof(int64_t);
  }
  bytes += cd.int64_values.size() * sizeof(int64_t);
  bytes += cd.compression_metadata.size();
  return bytes;
}

TEST(PAXCompressed, FileStoresCompressedData) {
  auto file = std::make_shared<MemoryFile>();

  const size_t num_values = 100'000;
  I64Column c1;
  I64Column c2;
  c1.reserve(num_values);
  c2.reserve(num_values);
  for (size_t i = 0; i < num_values; ++i) {
    c1.push_back(static_cast<int64_t>(i / 100));
    c2.push_back(1000 + static_cast<int64_t>(i % 8));
  }

  {
    auto writer = MakePaxFileWriter(file, MakeAdaptiveCompressor());
    writer->WriteRowGroup({c1, c2});
    writer->Finalize();
  }

  auto reader = MakePaxFileReader(file, MakeAdaptiveCompressor());
  EXPECT_EQ(reader->ReadColumn(0, 0), c1);
  EXPECT_EQ(reader->ReadColumn(0, 1), c2);

  auto adaptive = MakeAdaptiveCompressor();
  size_t expected_bytes = 0;
  expected_bytes += SizeOfCompressedData(adaptive->Compress(c1));
  expected_bytes += SizeOfCompressedData(adaptive->Compress(c2));

  constexpr size_t kOverhead = 4096;
  constexpr double kFactor = 1.2;

  const size_t file_bytes = static_cast<size_t>(file->Size());

  EXPECT_LE(file_bytes, static_cast<size_t>(expected_bytes * kFactor) + kOverhead)
      << "file_bytes = " << file_bytes << " expected = " << expected_bytes;
}

}  // namespace
}  // namespace db
