#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace db {

class IFile {
 public:
  virtual std::vector<uint8_t> Read(uint64_t offset, uint64_t bytes) const = 0;
  virtual void Write(uint64_t offset, const uint8_t* data, uint64_t size) = 0;
  virtual void Truncate(uint64_t size) = 0;
  virtual uint64_t Size() const = 0;

  virtual ~IFile() = default;
};

class SlicedFile {
 public:
  explicit SlicedFile(uint64_t page_size, std::shared_ptr<IFile> file)
      : page_size_(page_size), file_(file), empty_page_(page_size, 0) {}

  std::vector<uint8_t> ReadPage(uint64_t page_id) const { return file_->Read(page_id * page_size_, page_size_); }

  void WritePage(uint64_t page_id, const uint8_t* data) { file_->Write(page_size_ * page_id, data, page_size_); }

  void Truncate(uint64_t page_id) { file_->Truncate(page_id * page_size_); }

  void AppendPage() {
    uint64_t pages = PageCount();
    WritePage(pages, empty_page_.data());
  }

  uint64_t PageCount() const { return file_->Size() / page_size_; }

 private:
  const uint64_t page_size_;
  std::shared_ptr<IFile> file_;

  const std::vector<uint8_t> empty_page_;
};

}  // namespace db
