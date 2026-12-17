#include "db/access/btree/btree.h"

#include <cassert>
#include <compare>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "db/access/btree/sorted_page.h"
#include "db/common/comparator.h"
#include "db/common/macro.h"
#include "db/common/stream.h"
#include "db/marshalling/marshaller.h"
#include "db/storage/frame.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db {

namespace {

enum class PageType : uint8_t { kMetadata, kInternal, kLeaf };

class BTreeTypedFrame : public IFrame {
 public:
  BTreeTypedFrame(std::shared_ptr<IFrame> frame) : frame_(frame) {}

  uint8_t* Data() override { return frame_->Data() + sizeof(uint64_t); }
  uint64_t Size() override { return frame_->Size() - sizeof(uint64_t); }

  void MarkDirty() override { frame_->MarkDirty(); }

  PageType GetPageType() {
    uint8_t data = frame_->Data()[0];
    if (data <= 2) {
      return static_cast<PageType>(data);
    }
    throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": internal error. Unexpected page type " +
                             std::to_string(data));
  }

  void SetPageType(PageType type) {
    frame_->MarkDirty();
    frame_->Data()[0] = static_cast<uint8_t>(type);
  }

 private:
  std::shared_ptr<IFrame> frame_;
};

class BTreeMetadataPage {
 public:
  BTreeMetadataPage(std::shared_ptr<IFrame> frame) : frame_(frame) {}

  uint32_t GetRootPageId() { return *reinterpret_cast<uint32_t*>(frame_->Data()); }
  void SetRootPageId(uint32_t id) {
    frame_->MarkDirty();
    *reinterpret_cast<uint32_t*>(frame_->Data()) = id;
  }

 private:
  std::shared_ptr<IFrame> frame_;
};

class BTreeInternalFrame : public IFrame {
 public:
  BTreeInternalFrame(std::shared_ptr<IFrame> frame) : frame_(frame) {}

  uint8_t* Data() override { return frame_->Data() + sizeof(uint64_t); }
  uint64_t Size() override { return frame_->Size() - sizeof(uint64_t); }

  void MarkDirty() override { frame_->MarkDirty(); }

  uint32_t GetFirstPage() { return *reinterpret_cast<uint32_t*>(frame_->Data()); }
  void SetFirstPage(uint32_t id) {
    frame_->MarkDirty();
    *reinterpret_cast<uint32_t*>(frame_->Data()) = id;
  }

 private:
  std::shared_ptr<IFrame> frame_;
};

class BTreeLeafFrame : public IFrame {
 public:
  BTreeLeafFrame(std::shared_ptr<IFrame> frame) : frame_(frame) {}

  uint8_t* Data() override { return frame_->Data() + sizeof(uint64_t); }
  uint64_t Size() override { return frame_->Size() - sizeof(uint64_t); }

  void MarkDirty() override { frame_->MarkDirty(); }

  std::optional<uint32_t> GetPreviousPage() {
    uint32_t result = reinterpret_cast<uint32_t*>(frame_->Data())[0];
    if (result == std::numeric_limits<uint32_t>::max()) {
      return std::nullopt;
    }
    return result;
  }

  void SetPreviousPage(std::optional<uint32_t> id) {
    frame_->MarkDirty();
    reinterpret_cast<uint32_t*>(frame_->Data())[0] = id.value_or(std::numeric_limits<uint32_t>::max());
  }

  std::optional<uint32_t> GetNextPage() {
    uint32_t result = reinterpret_cast<uint32_t*>(frame_->Data())[1];
    if (result == std::numeric_limits<uint32_t>::max()) {
      return std::nullopt;
    }
    return result;
  }

  void SetNextPage(std::optional<uint32_t> id) {
    frame_->MarkDirty();
    reinterpret_cast<uint32_t*>(frame_->Data())[1] = id.value_or(std::numeric_limits<uint32_t>::max());
  }

 private:
  std::shared_ptr<IFrame> frame_;
};

class BTreeStream : public IStream<Tuple> {
 public:
  BTreeStream(std::shared_ptr<BTreeLeafFrame> frame, int64_t index, std::shared_ptr<const Schema> schema, std::shared_ptr<TupleComparator> comparator, std::shared_ptr<IBTreeFrameManager> frame_provider, bool is_backward=false)
      : frame_(frame), index_(index), started_(false), schema_(schema), comparator_(comparator), frame_provider_(frame_provider), page_(MakeSortedPage(frame, schema, comparator)), is_backward_(is_backward) {
  }
  std::optional<Tuple> Next() {
    if (!frame_ || page_->TupleCount() == 0) {
      return std::nullopt;
    }
    if (started_ || index_ == page_->TupleCount()) {
      started_ = true;
      if (is_backward_) {
        index_--;
      } else {
        index_++;
      }
      if (index_ >= page_->TupleCount() || index_ < 0) {
        std::optional<uint32_t> new_frame_id;
        if (!is_backward_) {
          new_frame_id = frame_->GetNextPage();
        } else {
          new_frame_id = frame_->GetPreviousPage();
        }
        if (!new_frame_id) {
          frame_ = nullptr;
          return std::nullopt;
        } else {
          auto typed_frame = std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(new_frame_id.value()));
          frame_ = std::make_shared<BTreeLeafFrame>(typed_frame);
          page_ = MakeSortedPage(frame_, schema_, comparator_);
          if (is_backward_) {
            index_ = page_->TupleCount() - 1;
          } else {
            index_ = 0;
          }
        }
      }
    } else {
      started_ = true;
    }
    return page_->LoadTuple(index_);
  }

 private:
  std::shared_ptr<BTreeLeafFrame> frame_;
  int64_t index_;
  bool started_;
  std::shared_ptr<const Schema> schema_;
  std::shared_ptr<TupleComparator> comparator_;
  std::shared_ptr<IBTreeFrameManager> frame_provider_;
  std::shared_ptr<ISortedPage> page_;
  bool is_backward_;
};

static Tuple AppendToTuple(Tuple input, int64_t new_value, int32_t old_tuple_size) {
  input.values.emplace_back(DatumStoreInt64(new_value));
  std::vector<uint8_t> bytes = input.is_null.Bytes();
  bytes.resize((old_tuple_size + 7 + 1) / 8);
  input.is_null = Bitmask(std::move(bytes));

  return input;
}

class BTreeImpl : public IBTree {
 public:
  static constexpr uint32_t kMetadataPage = 0;

  BTreeImpl(std::shared_ptr<IBTreeFrameManager> frame_provider, std::shared_ptr<const Schema> schema,
            std::shared_ptr<TupleComparator> comparator)
      : frame_provider_(frame_provider), schema_(schema), comparator_(comparator) {
    std::vector<TypeId> internal_types = schema->GetTypes();
    internal_types.emplace_back(type_id::kInt64);
    internal_schema_ = std::make_shared<const Schema>(internal_types);

    if (!frame_provider_->GetFrame(kMetadataPage)) {
      uint32_t created_frame = frame_provider_->CreateFrame();
      if (created_frame != kMetadataPage) {
        throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": frame 0 must be created");
      }
    }

    {
      auto frame = frame_provider_->GetFrame(kMetadataPage);
      auto typed_frame = std::make_shared<BTreeTypedFrame>(frame);
      page_size_ = frame->Size();
      if (typed_frame->GetPageType() != PageType::kMetadata) {
        throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": root frame type must be PageType::kMetadata");
      }

      metadata_page_ = std::make_shared<BTreeMetadataPage>(typed_frame);
    }

    if (metadata_page_->GetRootPageId() == 0) {
      auto [first_page, frame] = MakeNewLeafPage();
      metadata_page_->SetRootPageId(first_page);
    }
  }

  void Insert(Tuple tuple) override {
    std::vector<PathEntry> path = GetPath(tuple);
    auto leaf_frame = std::make_shared<BTreeLeafFrame>(path.back().frame);
    auto leaf_page = MakeSortedPage(leaf_frame, schema_, comparator_);
    if (leaf_page->FreeSpace() >= RequiredSpaceForTuple(tuple, true)) {
      leaf_page->AppendTuple(tuple);
      return;
    }
    auto [new_leaf_page_id, new_leaf_frame] = MakeNewLeafPage(path.back().frame_id, leaf_frame->GetNextPage());
    if (leaf_frame->GetNextPage()) {
      IdToLeaf(leaf_frame->GetNextPage().value())->SetPreviousPage(new_leaf_page_id);
    }
    leaf_frame->SetNextPage(new_leaf_page_id);
    auto new_leaf_page = leaf_page->Split(new_leaf_frame);
    AppendToCorrectPage(leaf_page, new_leaf_page, tuple);
    auto leaf_split_tuple = new_leaf_page->LoadTuple(0);
    Tuple internal_tuple = AppendToTuple(leaf_split_tuple, new_leaf_page_id, schema_->Size());
    uint64_t space_for_internal_tuple = RequiredSpaceForTuple(internal_tuple, false);
    for (int32_t path_id = path.size() - 2; path_id >= 0; path_id--) {
      auto frame = std::make_shared<BTreeInternalFrame>(path[path_id].frame);
      auto page = MakeSortedPage(frame, internal_schema_, comparator_);
      if (page->FreeSpace() >= space_for_internal_tuple) {
        page->AppendTuple(internal_tuple);
        return;
      }
      auto [new_page_id, new_frame] = MakeNewInternalPage();
      auto new_page = page->Split(new_frame);
      AppendToCorrectPage(page, new_page, internal_tuple);
      internal_tuple = new_page->LoadTuple(0);
      new_frame->SetFirstPage(DatumLoadInt64(internal_tuple.values.back()));
      internal_tuple.values.back() = DatumStoreInt64(new_page_id);
      new_page->DeleteTuple(0);
    }
    uint64_t frame_id = frame_provider_->CreateFrame();
    auto frame = frame_provider_->GetFrame(frame_id);
    auto typed_frame = std::make_shared<BTreeTypedFrame>(frame);
    typed_frame->SetPageType(PageType::kInternal);
    auto new_root_frame = std::make_shared<BTreeInternalFrame>(typed_frame);
    auto page = MakeSortedPage(new_root_frame, internal_schema_, comparator_);
    page->AppendTuple(internal_tuple);
    metadata_page_->SetRootPageId(frame_id);
    new_root_frame->SetFirstPage(path[0].frame_id);
  }

  std::pair<uint32_t, std::shared_ptr<BTreeInternalFrame>> MakeNewInternalPage() {
    uint32_t id = frame_provider_->CreateFrame();
    auto new_typed_frame = std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(id));
    new_typed_frame->SetPageType(PageType::kInternal);
    auto new_internal_frame = std::make_shared<BTreeInternalFrame>(new_typed_frame);

    return std::make_pair(id, new_internal_frame);
  }

  std::pair<uint32_t, std::shared_ptr<IFrame>> MakeNewLeafPage(std::optional<uint32_t> prev_page_id=std::nullopt, std::optional<uint32_t> next_page_id=std::nullopt) {
    uint32_t id = frame_provider_->CreateFrame();
    auto new_typed_frame = std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(id));
    new_typed_frame->SetPageType(PageType::kLeaf);
    auto new_leaf_frame = std::make_shared<BTreeLeafFrame>(new_typed_frame);
    new_leaf_frame->SetPreviousPage(prev_page_id);
    new_leaf_frame->SetNextPage(next_page_id);

    return std::make_pair(id, new_leaf_frame);
  }

  bool Remove(Tuple tuple) override {
    std::vector<PathEntry> path = GetPath(tuple);
    auto leaf_frame = std::make_shared<BTreeLeafFrame>(path.back().frame);
    auto leaf_page = MakeSortedPage(leaf_frame, schema_, comparator_);
    uint64_t index = leaf_page->LowerBound(tuple);
    if (index == leaf_page->TupleCount() || comparator_->Compare(leaf_page->LoadTuple(index), tuple) != std::strong_ordering::equal) {
      return false;
    }
    leaf_page->DeleteTuple(index);
    if (path.size() == 1) {
      return true;
    }
    bool merged = false;
    auto parent_frame = std::make_shared<BTreeInternalFrame>(path[path.size() - 2].frame);
    auto parent_page = MakeSortedPage(parent_frame, internal_schema_, comparator_);
    uint64_t parent_index = parent_page->UpperBound(tuple);
    if (parent_index < parent_page->TupleCount()) {
      uint64_t right_frame_id = DatumLoadInt64(parent_page->LoadTuple(parent_index).values.back());
      auto right_frame = IdToLeaf(right_frame_id);
      auto right_page = MakeSortedPage(right_frame, schema_, comparator_);
      if (IsNodeDeficient(right_page) && IsNodeDeficient(leaf_page) || (leaf_page->TupleCount() == 0)) {
        leaf_frame->SetNextPage(right_frame->GetNextPage());
        if (right_frame->GetNextPage()) {
          IdToLeaf(right_frame->GetNextPage().value())->SetPreviousPage(path.back().frame_id);
        }
        leaf_page->Merge(right_page);
        frame_provider_->DeleteFrame(right_frame_id);
        parent_page->DeleteTuple(parent_index);
        merged = true;
      }
    } else if (parent_index > 0) {
      uint64_t left_frame_id;
      if (parent_index == 1) {
        left_frame_id = parent_frame->GetFirstPage();
      } else {
        left_frame_id = DatumLoadInt64(parent_page->LoadTuple(parent_index - 2).values.back());
      }
      auto left_frame = IdToLeaf(left_frame_id);
      auto left_page = MakeSortedPage(left_frame, schema_, comparator_);
      if (IsNodeDeficient(left_page) && IsNodeDeficient(leaf_page) || (leaf_page->TupleCount() == 0)) {
        left_frame->SetNextPage(leaf_frame->GetNextPage());
        if (leaf_frame->GetNextPage()) {
          IdToLeaf(leaf_frame->GetNextPage().value())->SetPreviousPage(left_frame_id);
        }
        left_page->Merge(leaf_page);
        frame_provider_->DeleteFrame(path.back().frame_id);
        parent_page->DeleteTuple(parent_index - 1);
        merged = true;
      }
    }
    if (!merged) {
      return true;
    }

    for (int32_t path_id = path.size() - 2; path_id > 0; path_id--) {
      uint64_t page_id = path[path_id].frame_id;
      auto frame = std::make_shared<BTreeInternalFrame>(path[path_id].frame);
      auto page = MakeSortedPage(frame, internal_schema_, comparator_);
      if (!IsNodeDeficient(page)) {
        return true;
      }
      merged = false;
      auto parent_frame = std::make_shared<BTreeInternalFrame>(path[path_id - 1].frame);
      auto parent_page = MakeSortedPage(parent_frame, internal_schema_, comparator_);
      uint64_t parent_index = parent_page->UpperBound(tuple);
      if (parent_index < parent_page->TupleCount()) {
        uint64_t right_frame_id = DatumLoadInt64(parent_page->LoadTuple(parent_index).values.back());
        auto right_frame = IdToInternal(right_frame_id);
        auto right_page = MakeSortedPage(right_frame, internal_schema_, comparator_);
        if (IsNodeDeficient(right_page)) {
          page->Merge(right_page);
          Tuple parent_tuple_for_first = parent_page->LoadTuple(parent_index);
          parent_tuple_for_first.values.back() = right_frame->GetFirstPage();
          page->AppendTuple(parent_tuple_for_first);
          frame_provider_->DeleteFrame(right_frame_id);
          parent_page->DeleteTuple(parent_index);
          merged = true;
        }
      } else if (parent_index > 0) {
        uint64_t left_frame_id;
        if (parent_index == 1) {
          left_frame_id = parent_frame->GetFirstPage();
        } else {
          left_frame_id = DatumLoadInt64(parent_page->LoadTuple(parent_index - 2).values.back());
        }
        auto left_frame = IdToInternal(left_frame_id);
        auto left_page = MakeSortedPage(left_frame, internal_schema_, comparator_);
        if (IsNodeDeficient(left_page)) {
          left_page->Merge(page);
          Tuple parent_tuple_for_first = parent_page->LoadTuple(parent_index - 1);
          parent_tuple_for_first.values.back() = frame->GetFirstPage();
          left_page->AppendTuple(parent_tuple_for_first);
          frame_provider_->DeleteFrame(page_id);
          parent_page->DeleteTuple(parent_index - 1);
          merged = true;
        }
      }
      if (!merged) {
        return true;
      }
    }
    uint64_t root_frame_id = path[0].frame_id;
    auto root_frame = std::make_shared<BTreeInternalFrame>(path[0].frame);
    auto root_page = MakeSortedPage(root_frame, internal_schema_, comparator_);
    if (root_page->TupleCount() == 0) {
      metadata_page_->SetRootPageId(root_frame->GetFirstPage());
      frame_provider_->DeleteFrame(root_frame_id);
    }
    return true;
  }

  std::optional<Tuple> FindGreater(Tuple tuple) override {
    std::optional<TupleEntry> entry = FullFindGreater(tuple);
    if (!entry) {
      return std::nullopt;
    }
    return entry.value().tuple;
  }

  std::optional<Tuple> FindEqual(Tuple tuple) override {
    std::vector<PathEntry> path = GetPath(tuple);
    auto leaf_frame = std::make_shared<BTreeLeafFrame>(path.back().frame);
    auto leaf_page = MakeSortedPage(leaf_frame, schema_, comparator_);
    uint16_t pos = leaf_page->LowerBound(tuple);
    if (pos >= leaf_page->TupleCount()) {
      return std::nullopt;
    }
    Tuple leaf_tuple = leaf_page->LoadTuple(pos);
    if (comparator_->Compare(leaf_tuple, tuple) != std::strong_ordering::equal) {
      return std::nullopt;
    }
    return leaf_tuple; 
  }

  std::optional<Tuple> FindLess(Tuple tuple) override {
    std::optional<TupleEntry> entry = FullFindLess(tuple);
    if (!entry) {
      return std::nullopt;
    }
    return entry.value().tuple;
  }

  std::optional<Tuple> Max() override {
    std::vector<PathEntry> path = GetPath(std::nullopt, PathMode::Max);
    auto page = MakeSortedPage(std::make_shared<BTreeLeafFrame>(path.back().frame), schema_, comparator_);
    if (page->TupleCount() == 0) {
      return std::nullopt;
    }
    return page->LoadTuple(page->TupleCount() - 1);
  }

  std::optional<Tuple> Min() override {
    std::vector<PathEntry> path = GetPath(std::nullopt, PathMode::Min);
    auto page = MakeSortedPage(std::make_shared<BTreeLeafFrame>(path.back().frame), schema_, comparator_);
    if (page->TupleCount() == 0) {
      return std::nullopt;
    }
    return page->LoadTuple(0);
  }

  std::shared_ptr<IStream<Tuple>> MakeForwardScan(std::optional<Tuple> first_tuple) override {
    std::shared_ptr<BTreeLeafFrame> frame;
    uint64_t index;
    if (!first_tuple) {
      frame = std::make_shared<BTreeLeafFrame>(GetPath(std::nullopt, PathMode::Min).back().frame);
      index = 0;
    } else {
      frame = std::make_shared<BTreeLeafFrame>(GetPath(first_tuple).back().frame);
      auto page = MakeSortedPage(frame, schema_, comparator_);
      index = page->LowerBound(first_tuple.value());
    }
    return std::make_shared<BTreeStream>(frame, index, schema_, comparator_, frame_provider_, false);
  }

  std::shared_ptr<IStream<Tuple>> MakeBackwardScan(std::optional<Tuple> first_tuple) override {
    std::shared_ptr<BTreeLeafFrame> frame;
    int64_t index;
    if (!first_tuple) {
      frame = std::make_shared<BTreeLeafFrame>(GetPath(std::nullopt, PathMode::Max).back().frame);
      auto page = MakeSortedPage(frame, schema_, comparator_);
      index = page->TupleCount() - 1;
    } else {
      frame = std::make_shared<BTreeLeafFrame>(GetPath(first_tuple).back().frame);
      auto page = MakeSortedPage(frame, schema_, comparator_);
      index = page->UpperBound(first_tuple.value());
      if (index > 0) {
        index--;
      } else {
        if (frame->GetPreviousPage()) {
          frame = IdToLeaf(frame->GetPreviousPage().value());
        } else {
          frame = nullptr;
        }
      }
    }
    return std::make_shared<BTreeStream>(frame, index, schema_, comparator_, frame_provider_, true);
  }

  void Clear() {
    while (true) {
      std::optional<Tuple> min = Min();
      if (!min) {
        break;
      }
      Remove(min.value());
    }
  }

 private:
  struct PathEntry {
    uint32_t frame_id;
    std::shared_ptr<IFrame> frame;
  };

  struct TupleEntry {
    Tuple tuple;
    uint32_t tuple_index;
    uint32_t frame_id;
    std::shared_ptr<BTreeLeafFrame> frame;
  };

  enum class PathMode : uint8_t { Basic, Min, Max };

  std::optional<TupleEntry> FullFindLess(Tuple tuple) {
    std::vector<PathEntry> path = GetPath(tuple);
    auto leaf_frame = std::make_shared<BTreeLeafFrame>(path.back().frame);
    auto page = MakeSortedPage(leaf_frame, schema_, comparator_);
    if (page->TupleCount() == 0) {
      return std::nullopt;
    }
    uint64_t index = page->LowerBound(tuple);
    if (comparator_->Compare(page->LoadTuple(index), tuple) == std::strong_ordering::less) {
      return TupleEntry(page->LoadTuple(index), index, path.back().frame_id, leaf_frame);
    }
    if (index > 0) {
      return TupleEntry(page->LoadTuple(index - 1), index - 1, path.back().frame_id, leaf_frame);
    }
    std::optional<uint64_t> prev_page_id = std::make_shared<BTreeLeafFrame>(path.back().frame)->GetPreviousPage();
    if (!prev_page_id) {
      return std::nullopt;
    }
    auto prev_leaf_frame = IdToLeaf(prev_page_id.value());
    auto prev_page = MakeSortedPage(prev_leaf_frame, schema_, comparator_);
    index = prev_page->TupleCount() - 1;
    return TupleEntry(prev_page->LoadTuple(index), index, prev_page_id.value(), prev_leaf_frame);
  }

  std::optional<TupleEntry> FullFindGreater(Tuple tuple) {
    std::vector<PathEntry> path = GetPath(tuple);
    auto leaf_frame = std::make_shared<BTreeLeafFrame>(path.back().frame);
    auto page = MakeSortedPage(leaf_frame, schema_, comparator_);
    if (page->TupleCount() == 0) {
      return std::nullopt;
    }
    uint64_t index = page->LowerBound(tuple);
    if (comparator_->Compare(tuple, page->LoadTuple(index)) == std::strong_ordering::less) {
      return TupleEntry(page->LoadTuple(index), index, path.back().frame_id, leaf_frame);
    }
    if (index + 1 < page->TupleCount()) {
      return TupleEntry(page->LoadTuple(index + 1), index + 1, path.back().frame_id, leaf_frame);
    }
    std::optional<uint64_t> next_page_id = std::make_shared<BTreeLeafFrame>(path.back().frame)->GetNextPage();
    if (!next_page_id) {
      return std::nullopt;
    }
    auto next_frame = IdToLeaf(next_page_id.value());
    auto next_page = MakeSortedPage(next_frame, schema_, comparator_);
    return TupleEntry(next_page->LoadTuple(0), 0, next_page_id.value(), next_frame);
  }

  void AppendToCorrectPage(std::shared_ptr<ISortedPage> left, std::shared_ptr<ISortedPage> right, Tuple tuple) {
    if (comparator_->Compare(tuple, right->LoadTuple(0)) == std::strong_ordering::less) {
      left->AppendTuple(tuple);
    } else {
      right->AppendTuple(tuple);
    }
  }

  std::shared_ptr<BTreeLeafFrame> IdToLeaf(uint64_t frame_id) {
    return std::make_shared<BTreeLeafFrame>(std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(frame_id)));
  }

  std::shared_ptr<BTreeInternalFrame> IdToInternal(uint64_t frame_id) {
    return std::make_shared<BTreeInternalFrame>(std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(frame_id)));
  }

  std::vector<PathEntry> GetPath(std::optional<Tuple> input_tuple, PathMode mode=PathMode::Basic) {
    if (!input_tuple && mode == PathMode::Basic) {
      throw std::runtime_error("cannot tuple nullopt when pathmode baisc");
    }
    uint32_t current_frame_id = metadata_page_->GetRootPageId();
    auto current_frame = std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(current_frame_id));

    if (current_frame->GetPageType() == PageType::kMetadata) {
      throw std::runtime_error(std::string(__PRETTY_FUNCTION__) +
                               ": internal error. Root page cannot have kMetadata type");
    }

    std::vector<PathEntry> path;
    path.push_back(PathEntry{.frame_id = current_frame_id, .frame = current_frame});

    while (current_frame->GetPageType() != PageType::kLeaf) {
      auto internal_frame = std::make_shared<BTreeInternalFrame>(current_frame);
      auto internal_page = MakeSortedPage(internal_frame, internal_schema_, comparator_);

      std::optional<uint32_t> page_id_to_explore = std::nullopt;

      if (mode == PathMode::Basic) {
        for (uint16_t i = internal_page->TupleCount(); i >= 1; --i) {
          auto split_key = internal_page->LoadTuple(i - 1);
          auto result = comparator_->Compare(input_tuple.value(), split_key);
          if (result != std::strong_ordering::less) {
            page_id_to_explore = DatumLoadInt64(split_key.values.back());
            break;
          }
        }

        if (page_id_to_explore == std::nullopt) {
          page_id_to_explore = internal_frame->GetFirstPage();
        }
      } else if (mode == PathMode::Min) {
        page_id_to_explore = internal_frame->GetFirstPage();
      } else if (mode == PathMode::Max) {
        if (internal_page->TupleCount() > 0) {
          page_id_to_explore = DatumLoadInt64(internal_page->LoadTuple(internal_page->TupleCount() - 1).values.back());
        } else {
          page_id_to_explore = internal_frame->GetFirstPage();
        }
      }

      auto frame_to_go = std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(*page_id_to_explore));

      current_frame = frame_to_go;
      current_frame_id = *page_id_to_explore;

      path.push_back(PathEntry{.frame_id = current_frame_id, .frame = current_frame});
    }

    return path;
  }

  bool IsNodeDeficient(std::shared_ptr<ISortedPage> page) { return 2 * page_size_ < 3 * page->FreeSpace(); }

  uint32_t RequiredSpaceForTuple(const Tuple& tuple, bool is_leaf) {
    if (is_leaf) {
      return Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_) + sizeof(uint16_t);
    } else {
      return Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, internal_schema_) + sizeof(uint16_t);
    }
  }

  std::shared_ptr<IBTreeFrameManager> frame_provider_;
  std::shared_ptr<const Schema> schema_;
  std::shared_ptr<const Schema> internal_schema_;
  std::shared_ptr<TupleComparator> comparator_;
  std::shared_ptr<BTreeMetadataPage> metadata_page_;
  uint32_t page_size_;
};

}  // namespace

std::shared_ptr<IBTree> MakeBTree(std::shared_ptr<IBTreeFrameManager> frame_provider,
                                  std::shared_ptr<const Schema> schema, std::shared_ptr<TupleComparator> comparator) {
  return std::make_shared<BTreeImpl>(frame_provider, schema, comparator);
}

}  // namespace db
