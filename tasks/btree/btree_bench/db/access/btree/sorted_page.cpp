#include "db/access/btree/sorted_page.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <vector>
#include <ranges>
#include <cstring>

#include "db/common/comparator.h"
#include "db/common/macro.h"
#include "db/marshalling/marshaller.h"
#include "db/types/tuple.h"

namespace db {

namespace {
struct SortedPage {
  struct Header {
    uint16_t pd_lower, pd_upper;
    void Init(uint16_t page_length) {
      pd_lower = 0;
      pd_upper = page_length - sizeof(Header);
    }
    bool IsInitialized() {
      return pd_upper > 0;
    }
  };

  uint8_t* ReserveData(uint16_t data_size, uint16_t pos) {
    header.pd_upper -= data_size;
    std::memmove(data + (pos + 1) * 2, data + pos * 2, 2 * (header.pd_lower / 2 - pos));
    std::memcpy(data + pos * 2, &header.pd_upper, 2);
    header.pd_lower += 2;
    return data + header.pd_upper;
  }

  uint8_t* GetData(uint16_t lower_ind) {
    uint16_t position = 0;
    std::memcpy(&position, data + lower_ind * 2, 2);
    return data + position;
  }

  void DeleteData(uint16_t pos, uint16_t space) {
    if (pos >= NTuples()) {
      return;
    }
    uint16_t tuple_pos = 0;
    std::memcpy(&tuple_pos, data + pos * 2, 2);
    std::memmove(data + pos * 2, data + (pos + 1) * 2, 2 * (header.pd_lower / 2 - pos - 1));
    header.pd_lower -= 2;
    for (uint16_t pos = 0; pos < header.pd_lower / 2; pos++) {
      uint16_t cur_tuple_pos = 0;
      memcpy(&cur_tuple_pos, data + pos * 2, 2);
      if (cur_tuple_pos < tuple_pos) {
        cur_tuple_pos += space;
        memcpy(data + pos * 2, &cur_tuple_pos, 2);
      }
    }
    std::memmove(data + header.pd_upper + space, data + header.pd_upper, tuple_pos - header.pd_upper);
    header.pd_upper += space;
  }

  uint16_t NTuples() const {
    return header.pd_lower / 2;
  }

  uint16_t FreeSpace() const {
    return header.pd_upper - header.pd_lower;
  }

  Header header;
  uint8_t data[];
};

}  // namespace

class SortedPageImpl : public ISortedPage {
 public:
  explicit SortedPageImpl(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema,
                          std::shared_ptr<TupleComparator> comparator)
      : frame_(frame), schema_(std::move(schema)), comparator_(comparator), page_(reinterpret_cast<SortedPage*>(frame->Data())) {
    if (!page_->header.IsInitialized()) {
      page_->header.Init(frame_->Size());
    }
  }

  uint16_t LowerBound(const Tuple& tuple) {
    auto indexes = std::views::iota(static_cast<uint16_t>(0), page_->NTuples());
    uint16_t pos = std::lower_bound(indexes.begin(), indexes.end(), tuple, [&](uint16_t a, const Tuple& target_tuple){
      return comparator_->Compare(LoadTuple(a), target_tuple) < 0;
    }) - indexes.begin();
    return pos;
  }

  uint16_t UpperBound(const Tuple& tuple) {
    uint16_t pos = LowerBound(tuple);
    if (pos < TupleCount() && comparator_->Compare(LoadTuple(pos), tuple) == std::strong_ordering::equal) {
      pos++;
    }
    return pos;
  }

  uint16_t AppendTuple(const Tuple& tuple) override {
    frame_->MarkDirty();
    uint16_t pos = LowerBound(tuple);
    uint16_t space_for_tuple = Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_);
    uint8_t* data_ptr = page_->ReserveData(space_for_tuple, pos);
    Marshaller::StoreTuple(tuple.values, tuple.is_null, schema_, data_ptr);
    return pos;
  }

  void DeleteTuple(uint16_t id) override {
    frame_->MarkDirty();
    Tuple tuple = LoadTuple(id);
    uint16_t tuple_space = Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_);
    page_->DeleteData(id, tuple_space);
  }

  Tuple LoadTuple(uint16_t id) override {
    if (id >= page_->NTuples()) {
      throw std::runtime_error("out of range");
    }
    uint8_t* data_ptr = page_->GetData(id);
    return Marshaller::LoadTuple(schema_, data_ptr);
  }

  uint16_t TupleCount() override {
    return page_->NTuples();
  }

  uint16_t FreeSpace() override {
    return page_->FreeSpace();
  }

  void Merge(std::shared_ptr<ISortedPage> other) override {
    for (uint16_t i = 0; i < other->TupleCount(); i++) {
      AppendTuple(other->LoadTuple(i));
    }
  }

  std::shared_ptr<ISortedPage> Split(std::shared_ptr<IFrame> new_frame) override {
    std::shared_ptr<ISortedPage> new_page = MakeSortedPage(new_frame, schema_, comparator_);
    uint16_t n_tuples = page_->NTuples();
    for (int16_t i = n_tuples - 1; i >= n_tuples / 2; i--) {
      new_page->AppendTuple(LoadTuple(i));
      DeleteTuple(i);
    }
    return new_page;
  }

 private:
  std::shared_ptr<IFrame> frame_;
  std::shared_ptr<const Schema> schema_;
  std::shared_ptr<TupleComparator> comparator_;
  SortedPage* page_;
};

std::shared_ptr<ISortedPage> MakeSortedPage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema,
                                            std::shared_ptr<TupleComparator> comparator) {
  return std::make_shared<SortedPageImpl>(frame, schema, comparator);
}

}  // namespace db
