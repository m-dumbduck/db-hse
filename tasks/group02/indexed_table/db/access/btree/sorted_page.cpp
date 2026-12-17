#include "db/access/btree/sorted_page.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <vector>

#include "db/common/comparator.h"
#include "db/common/macro.h"
#include "db/marshalling/marshaller.h"
#include "db/types/tuple.h"

namespace db {

namespace {
struct SortedPage {
  struct Header {
    // TODO: your code goes here
  };

  Header header;
  uint8_t data[];
};

}  // namespace

class SortedPageImpl : public ISortedPage {
 public:
  explicit SortedPageImpl(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema,
                          std::shared_ptr<TupleComparator> comparator)
      : frame_(frame), schema_(std::move(schema)), comparator_(comparator) {}

  uint16_t AppendTuple(const Tuple& tuple) override { THROW_NOT_IMPLEMENTED; }

  void DeleteTuple(uint16_t id) override { THROW_NOT_IMPLEMENTED; }

  Tuple LoadTuple(uint16_t id) override { THROW_NOT_IMPLEMENTED; }

  uint16_t TupleCount() override { THROW_NOT_IMPLEMENTED; }

  uint16_t FreeSpace() override { THROW_NOT_IMPLEMENTED; }

  void Merge(std::shared_ptr<ISortedPage> other) override { THROW_NOT_IMPLEMENTED; }

  std::shared_ptr<ISortedPage> Split(std::shared_ptr<IFrame> new_frame) override { THROW_NOT_IMPLEMENTED; }

 private:
  std::shared_ptr<IFrame> frame_;
  std::shared_ptr<const Schema> schema_;
  std::shared_ptr<TupleComparator> comparator_;
};

std::shared_ptr<ISortedPage> MakeSortedPage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema,
                                            std::shared_ptr<TupleComparator> comparator) {
  return std::make_shared<SortedPageImpl>(frame, schema, comparator);
}

}  // namespace db
