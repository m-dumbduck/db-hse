#include "db/access/lsm/sstable.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "db/access/lsm/types.h"
#include "db/common/macro.h"

namespace db::lsm {
namespace {

class FileSSTableReader final : public ISSTableReader {
 private:
 public:
  explicit FileSSTableReader(std::shared_ptr<const db::IFile> file) : file_(std::move(file)) { THROW_NOT_IMPLEMENTED; }

  std::shared_ptr<IStream<std::pair<InternalKey, Value>>> MakeScan() const override { THROW_NOT_IMPLEMENTED; }

  std::shared_ptr<IStream<std::pair<InternalKey, Value>>> MakeScanFrom(const UserKey& start_key) const override {
    THROW_NOT_IMPLEMENTED;
  }

  GetKind Get(const UserKey& user_key, Value* out_value,
              uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const override {
    THROW_NOT_IMPLEMENTED;
  }

 private:
  std::shared_ptr<const db::IFile> file_;
};

class FileSSTableBuilder final : public ISSTableBuilder {
 public:
  explicit FileSSTableBuilder(std::shared_ptr<db::IFile> file) : file_(std::move(file)) {}

  void Add(const InternalKey& k, const Value& v) override { THROW_NOT_IMPLEMENTED; }

  void Finish() override { THROW_NOT_IMPLEMENTED; }

 private:
  std::shared_ptr<db::IFile> file_;
};

class SSTableFactory final : public ISSTableSerializer {
 public:
  std::shared_ptr<ISSTableReader> FromFile(const std::shared_ptr<const db::IFile>& file) const override {
    return std::make_shared<FileSSTableReader>(file);
  }
  std::unique_ptr<ISSTableBuilder> NewFileBuilder(const std::shared_ptr<db::IFile>& file) const override {
    return std::make_unique<FileSSTableBuilder>(file);
  }
};

}  // namespace

std::shared_ptr<ISSTableSerializer> MakeSSTableFileFactory() { return std::make_shared<SSTableFactory>(); }

}  // namespace db::lsm
