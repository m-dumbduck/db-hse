#include "db/access/columnar/pax.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/access/columnar/compressor.h"
#include "db/common/macro.h"

namespace db {

namespace {

struct FileColumnMetadata {
  int64_t min_value = 0;
  int64_t max_value = 0;
  uint64_t offset = 0;
  uint64_t length = 0;
};
struct FileRowGroupMetadata {
  uint64_t row_count = 0;
  std::vector<FileColumnMetadata> columns;
};


void AddUInt64(std::vector<uint8_t>& buf, uint64_t x) {
  size_t pos = buf.size();
  buf.resize(pos + sizeof(x));
  std::memcpy(buf.data() + pos, &x, sizeof(x));
}

uint64_t ReadUInt64(const std::vector<uint8_t>& buf, size_t pos) {
  uint64_t x;
  std::memcpy(&x, buf.data() + pos, sizeof(x));
  return x;
}

std::vector<uint8_t> Serialize(const ICompressor::CompressedData& data) {
  std::vector<uint8_t> buf;
  AddUInt64(buf, data.byte_columns.size());
  for (const auto& col : data.byte_columns) {
    AddUInt64(buf, col.size());
    buf.insert(buf.end(), col.begin(), col.end());
  }
  AddUInt64(buf, data.int64_columns.size());
  for (const auto& col : data.int64_columns) {
    AddUInt64(buf, col.size());
    for (int64_t x : col) {
      AddUInt64(buf, x);
    }
  }
  AddUInt64(buf, data.int64_values.size());
  for (int64_t x : data.int64_values) {
    AddUInt64(buf, x);
  }
  AddUInt64(buf, data.compression_metadata.size());
  buf.insert(buf.end(), data.compression_metadata.begin(), data.compression_metadata.end());
  return buf;
}

ICompressor::CompressedData Deserialize(const std::vector<uint8_t>& buf) {
  ICompressor::CompressedData data;
  size_t pos = 0;
  uint64_t count = ReadUInt64(buf, pos);
  pos += sizeof(uint64_t);
  for (uint64_t i = 0; i < count; i++) {
    uint64_t len = ReadUInt64(buf, pos);
    pos += sizeof(uint64_t);
    data.byte_columns.push_back(U8Column(buf.begin() + pos, buf.begin() + pos + len));
    pos += len;
  }
  count = ReadUInt64(buf, pos);
  pos += sizeof(uint64_t);
  for (uint64_t i = 0; i < count; i++) {
    uint64_t len = ReadUInt64(buf, pos);
    pos += sizeof(uint64_t);
    I64Column col;
    for (uint64_t j = 0; j < len; j++) {
      col.push_back(ReadUInt64(buf, pos));
      pos += sizeof(uint64_t);
    }
    data.int64_columns.push_back(col);
  }
  count = ReadUInt64(buf, pos);
  pos += sizeof(uint64_t);
  for (uint64_t i = 0; i < count; i++) {
    data.int64_values.push_back(ReadUInt64(buf, pos));
    pos += sizeof(uint64_t);
  }
  count = ReadUInt64(buf, pos);
  pos += sizeof(uint64_t);
  data.compression_metadata = U8Column(buf.begin() + pos, buf.begin() + pos + count);

  return data;
}


class PaxFileWriter : public IPaxFileWriter {
 public:
  PaxFileWriter(std::shared_ptr<IFile> file, std::shared_ptr<const ICompressor> compressor)
      : file_(file), compressor_(compressor), offset_(0), finalized_(false) {
  }

  void WriteRowGroup(const std::vector<I64Column>& columns) override {
    if (finalized_) {
      throw std::logic_error("you have already called Finalize");
    }
    if (row_groups_.size() == 0) {
      column_count_ = columns.size();
    }
    if (row_groups_.size() > 0 && columns.size() != column_count_) {
      throw std::runtime_error("column count do not match");
    }
    for (const auto& col : columns) {
      if (col.size() != columns[0].size()) {
        throw std::runtime_error("column sizes do not match");
      }
    }

    row_groups_.push_back({.row_count=columns[0].size()});
    for (const auto& col : columns) {
      uint64_t length = col.size() * sizeof(int64_t);
      if (compressor_) {
        std::vector<uint8_t> bytes = Serialize(compressor_->Compress(col));
        length = bytes.size();
        file_->Write(offset_, bytes.data(), length);
      } else {
        file_->Write(offset_, reinterpret_cast<const uint8_t*>(col.data()), length);
      }
      row_groups_.back().columns.push_back({
        .min_value=*std::min_element(col.begin(), col.end()),
        .max_value=*std::max_element(col.begin(), col.end()),
        .offset=offset_,
        .length=length
      });
      offset_ += length;
    }

  }
  void Finalize() override {
    uint64_t metadata_offset = offset_;
    file_->Write(offset_, reinterpret_cast<const uint8_t*>(&column_count_), sizeof(column_count_));
    offset_ += sizeof(column_count_);
    uint64_t row_group_count = row_groups_.size();
    file_->Write(offset_, reinterpret_cast<const uint8_t*>(&row_group_count), sizeof(row_group_count));
    offset_ += sizeof(row_group_count);
    for (const auto& row_group : row_groups_) {
      file_->Write(offset_, reinterpret_cast<const uint8_t*>(&row_group.row_count), sizeof(row_group.row_count));
      offset_ += sizeof(row_group.row_count);
      file_->Write(offset_, reinterpret_cast<const uint8_t*>(row_group.columns.data()), row_group.columns.size() * sizeof(FileColumnMetadata));
      offset_ += row_group.columns.size() * sizeof(FileColumnMetadata);
    }
    file_->Write(offset_, reinterpret_cast<const uint8_t*>(&metadata_offset), sizeof(metadata_offset));
    finalized_ = true;
  }

private:
  std::shared_ptr<IFile> file_;
  std::shared_ptr<const ICompressor> compressor_;
  uint64_t offset_;
  bool finalized_;
  uint64_t column_count_ = 0;
  std::vector<FileRowGroupMetadata> row_groups_;
};



class PaxFileReader : public IPaxFileReader {
 public:
  PaxFileReader(std::shared_ptr<const IFile> file, std::shared_ptr<const ICompressor> compressor)
      : file_(file), compressor_(compressor) {
    uint64_t size = file_->Size();
    uint64_t metadata_offset = ReadUInt64(file_->Read(size - sizeof(uint64_t), sizeof(uint64_t)), 0);

    std::vector<uint8_t> metadata_bytes = file_->Read(metadata_offset, size - sizeof(uint64_t) - metadata_offset);
    uint64_t column_count = ReadUInt64(metadata_bytes, 0);
    uint64_t row_group_count = ReadUInt64(metadata_bytes, sizeof(uint64_t));
    
    uint64_t pos = 2 * sizeof(uint64_t);
    for (uint64_t row_group_ind = 0; row_group_ind < row_group_count; row_group_ind++) {
      uint64_t row_count = ReadUInt64(metadata_bytes, pos);
      pos += sizeof(uint64_t);
      std::vector<FileColumnMetadata> columns(column_count);
      std::memcpy(columns.data(), metadata_bytes.data() + pos, column_count * sizeof(FileColumnMetadata));
      pos += column_count * sizeof(FileColumnMetadata);

      RowGroupMetadata row_group_metadata;
      row_group_metadata.row_count = row_count;
      for (const auto& col : columns) {
        row_group_metadata.columns.push_back({.min_value = col.min_value, .max_value = col.max_value});
      }
      
      if (row_group_ind == 0) {
        metadata_.columns.resize(column_count);
        for (uint64_t column_ind = 0; column_ind < column_count; column_ind++) {
          metadata_.columns[column_ind].min_value = columns[column_ind].min_value;
          metadata_.columns[column_ind].max_value = columns[column_ind].max_value;
        }
      } else {
        for (uint64_t column_ind = 0; column_ind < column_count; column_ind++) {
          metadata_.columns[column_ind].min_value = std::min(metadata_.columns[column_ind].min_value, columns[column_ind].min_value);
          metadata_.columns[column_ind].max_value = std::max(metadata_.columns[column_ind].max_value, columns[column_ind].max_value);
        }
      }
      metadata_.row_count += row_count;
      metadata_.row_groups.push_back(row_group_metadata);
      row_groups_.push_back({.row_count=row_count, .columns=columns});
    }
  }


  I64Column ReadColumn(uint64_t row_group, uint64_t column) const override {
    const FileColumnMetadata& block = row_groups_[row_group].columns[column];
    std::vector<uint8_t> bytes = file_->Read(block.offset, block.length);
    if (compressor_) {
      return compressor_->Decompress(Deserialize(bytes));
    }
    I64Column result(block.length / sizeof(int64_t));
    std::memcpy(result.data(), bytes.data(), block.length);
    return result;
  }
  const PaxFileMetadata& GetFileMetadata() const override {
     return metadata_; 
  }

 private:
  std::shared_ptr<const IFile> file_;
  std::shared_ptr<const ICompressor> compressor_;
  PaxFileMetadata metadata_;
  std::vector<FileRowGroupMetadata> row_groups_; 
};






}



std::shared_ptr<IPaxFileWriter> MakePaxFileWriter(std::shared_ptr<IFile> file,
                                                  std::shared_ptr<const ICompressor> compressor) {
  return std::make_shared<PaxFileWriter>(file, compressor);
}

std::shared_ptr<IPaxFileReader> MakePaxFileReader(std::shared_ptr<const IFile> file,
                                                  std::shared_ptr<const ICompressor> compressor) {
  return std::make_shared<PaxFileReader>(file, compressor);
}

}  // namespace db
