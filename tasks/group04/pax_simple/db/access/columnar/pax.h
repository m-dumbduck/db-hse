#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "db/access/columnar/column.h"
#include "db/access/columnar/compressor.h"
#include "db/storage/file.h"

namespace db {

struct ColumnMetadata {
  int64_t min_value = 0;
  int64_t max_value = 0;
};

struct RowGroupMetadata {
  uint64_t row_count = 0;
  std::vector<ColumnMetadata> columns;
};

struct PaxFileMetadata {
  uint64_t row_count = 0;
  std::vector<ColumnMetadata> columns;  // min/max for file
  std::vector<RowGroupMetadata> row_groups;
};

class IPaxFileReader {
 public:
  virtual I64Column ReadColumn(uint64_t row_group, uint64_t column) const = 0;
  virtual const PaxFileMetadata& GetFileMetadata() const = 0;

  virtual ~IPaxFileReader() = default;
};

class IPaxFileWriter {
 public:
  virtual void WriteRowGroup(const std::vector<I64Column>& columns) = 0;
  virtual void Finalize() = 0;

  virtual ~IPaxFileWriter() = default;
};

std::shared_ptr<IPaxFileWriter> MakePaxFileWriter(std::shared_ptr<IFile> file,
                                                  std::shared_ptr<const ICompressor> compressor = nullptr);
std::shared_ptr<IPaxFileReader> MakePaxFileReader(std::shared_ptr<const IFile> file,
                                                  std::shared_ptr<const ICompressor> compressor = nullptr);

}  // namespace db
