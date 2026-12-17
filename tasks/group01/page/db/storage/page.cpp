#include "db/storage/page.h"

#include <cstdint>
#include <stdexcept>

#include "db/common/macro.h"
#include "db/marshalling/marshaller.h"
#include "db/types/tuple.h"

namespace db {

namespace {
struct Page {
  struct Header {
    // TODO: your code goes here
  };

  Header header;
  uint8_t data[];
};

}  // namespace

class TablePage : public ITablePage {
 public:
  explicit TablePage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema)
      : frame_(frame), schema_(std::move(schema)) {
    THROW_NOT_IMPLEMENTED;
  }

  TupleLocalId AppendTuple(const Tuple& tuple) override { THROW_NOT_IMPLEMENTED; }

  void DeleteTuple(TupleLocalId id) override { THROW_NOT_IMPLEMENTED; }

  std::optional<Tuple> LoadTuple(TupleLocalId id) override { THROW_NOT_IMPLEMENTED; }

  TupleLocalId TupleCount() override { THROW_NOT_IMPLEMENTED; }

  uint16_t FreeSpace() override { THROW_NOT_IMPLEMENTED; }

  void Vacuum() override { THROW_NOT_IMPLEMENTED; }

 private:
  std::shared_ptr<IFrame> frame_;
  std::shared_ptr<const Schema> schema_;
};

std::shared_ptr<ITablePage> MakeTablePage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema) {
  return std::make_shared<TablePage>(frame, schema);
}

}  // namespace db
