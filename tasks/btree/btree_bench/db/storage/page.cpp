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
    uint16_t pd_lower, pd_upper, deleted_count, page_size;
    void Init(uint16_t page_sz) {
      pd_lower = 0;
      pd_upper = page_sz - sizeof(Header);
      deleted_count = 0;
      page_size = page_sz;
    }
    bool IsInitialized() {
      return pd_upper > 0;
    }
  };

  uint16_t GetFreeSlot() {
    for (uint16_t i = 0; i < NTuples(); i++) {
      uint16_t link = 0;
      std::memcpy(&link, data + 2 * i, 2);
      if (link == 0) {
        return i;
      }
    }
    return NTuples();
  }

  std::pair<uint8_t*, uint16_t> ReserveData(uint16_t data_size) {
    uint16_t free_slot = GetFreeSlot();
    header.pd_upper -= data_size;
    std::memcpy(data + free_slot * 2, &header.pd_upper, 2);
    if (free_slot * 2 == header.pd_lower) {
      header.pd_lower += 2;
    }
    return {data + header.pd_upper, free_slot};
  }

  uint8_t* GetData(uint16_t lower_ind) {
    uint16_t position = 0;
    std::memcpy(&position, data + lower_ind * 2, 2);
    if (position == 0) {
      return nullptr;
    }
    return data + position;
  }

  void DeleteData(uint16_t lower_ind) {
    if (lower_ind >= NTuples()) {
      return;
    }
    header.deleted_count++;
    uint16_t zero = 0;
    std::memcpy(data + lower_ind * 2, &zero, 2);
  }

  uint16_t NTuples() const {
    return header.pd_lower / 2;
  }

  uint16_t FreeSpace() const {
    return header.pd_upper - header.pd_lower;
  }

  void Clear() {
    header.Init(header.page_size);
  }

  uint16_t NDeleted() const {
    return header.deleted_count;
  }

  Header header;
  uint8_t data[];
};

}  // namespace

class TablePage : public ITablePage {
 public:
  explicit TablePage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema)
      : frame_(frame), schema_(std::move(schema)), page_(reinterpret_cast<Page*>(frame->Data())) {
    if (!page_->header.IsInitialized()) {
      page_->header.Init(frame_->Size());
    }

  }

  TupleLocalId AppendTuple(const Tuple& tuple) override {
    frame_->MarkDirty();
    uint16_t space_for_tuple = Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_);
    if (space_for_tuple > page_->FreeSpace()) {
      throw std::runtime_error("not enough free space on page");
    }
    auto [data_ptr, local_id] = page_->ReserveData(space_for_tuple);
    Marshaller::StoreTuple(tuple.values, tuple.is_null, schema_, data_ptr);
    return local_id;
  }

  void DeleteTuple(TupleLocalId id) override {
    frame_->MarkDirty();
    page_->DeleteData(id);
  }

  void ReplaceTuple(TupleLocalId id, const Tuple& tuple) {
    std::optional<Tuple> old_tuple = LoadTuple(id);
    if (!old_tuple) {
      throw std::runtime_error("cannot update deleted tuple");
    }
    if (RequiredSpace(old_tuple.value()) != RequiredSpace(tuple)) {
      throw std::runtime_error("old_tuple size must be equal to tuple size");
    }
    uint8_t* data_ptr = page_->GetData(id);
    frame_->MarkDirty();
    Marshaller::StoreTuple(tuple.values, tuple.is_null, schema_, data_ptr);
  }

  std::optional<Tuple> LoadTuple(TupleLocalId id) override {
    uint8_t* data_ptr = page_->GetData(id);
    if (!data_ptr) {
      return std::nullopt;
    }
    return Marshaller::LoadTuple(schema_, data_ptr);
  }

  TupleLocalId TupleCount() override {
    return page_->NTuples();
  }

  uint16_t FreeSpace() override {
    return std::max(static_cast<int32_t>(page_->FreeSpace()) - 2, 0);
  }

  void Vacuum() override {
    if (page_->NDeleted() == 0) {
      return;
    }
    frame_->MarkDirty();
    std::vector<Tuple> tuples;
    for (TupleLocalId i = 0; i < page_->NTuples(); i++) {
      std::optional<Tuple> tuple = LoadTuple(i);
      if (tuple) {
        tuples.emplace_back(tuple.value());
      }
    }
    page_->Clear();
    for (const Tuple& tuple : tuples) {
      AppendTuple(tuple);
    }
  }

 private:
  std::shared_ptr<IFrame> frame_;
  std::shared_ptr<const Schema> schema_;
  Page* page_;

  uint64_t RequiredSpace(const Tuple& tuple) {
    return Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_);
  }
};

std::shared_ptr<ITablePage> MakeTablePage(std::shared_ptr<IFrame> frame, std::shared_ptr<const Schema> schema) {
  return std::make_shared<TablePage>(frame, schema);
}

}  // namespace db
