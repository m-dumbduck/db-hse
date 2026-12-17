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
  // TODO: your code goes here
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
    auto [new_leaf_page_id, new_leaf_page] = SplitPage(leaf_page, PageType::kLeaf);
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
      auto [new_page_id, new_page] = SplitPage(page, PageType::kInternal);
      AppendToCorrectPage(page, new_page, internal_tuple);
      internal_tuple = new_page->LoadTuple(0);
      internal_tuple.values.back() = DatumStoreInt64(new_page_id);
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

  std::pair<uint32_t, std::shared_ptr<IFrame>> MakeNewLeafPage() {
    uint32_t id = frame_provider_->CreateFrame();
    auto new_typed_frame = std::make_shared<BTreeTypedFrame>(frame_provider_->GetFrame(id));
    new_typed_frame->SetPageType(PageType::kLeaf);
    auto new_leaf_frame = std::make_shared<BTreeLeafFrame>(new_typed_frame);

    new_leaf_frame->SetPreviousPage(std::nullopt);
    new_leaf_frame->SetNextPage(std::nullopt);

    return std::make_pair(id, new_leaf_frame);
  }

  bool Remove(Tuple tuple) override { THROW_NOT_IMPLEMENTED; }

  std::optional<Tuple> FindGreater(Tuple tuple) override { THROW_NOT_IMPLEMENTED; }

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

  std::optional<Tuple> FindLess(Tuple tuple) override { THROW_NOT_IMPLEMENTED; }

  std::optional<Tuple> Max() override { THROW_NOT_IMPLEMENTED; }

  std::optional<Tuple> Min() override { THROW_NOT_IMPLEMENTED; }

  std::shared_ptr<IStream<Tuple>> MakeForwardScan(std::optional<Tuple> first_tuple) override { THROW_NOT_IMPLEMENTED; }

  std::shared_ptr<IStream<Tuple>> MakeBackwardScan(std::optional<Tuple> first_tuple) override { THROW_NOT_IMPLEMENTED; }

 private:
  struct PathEntry {
    uint32_t frame_id;
    std::shared_ptr<IFrame> frame;
  };

  std::pair<uint64_t, std::shared_ptr<ISortedPage>> SplitPage(std::shared_ptr<ISortedPage> page, PageType page_type) {
    uint64_t new_frame_id = frame_provider_->CreateFrame();
    auto new_frame = frame_provider_->GetFrame(new_frame_id);
    auto new_typed_frame = std::make_shared<BTreeTypedFrame>(new_frame);
    new_typed_frame->SetPageType(page_type);
    std::shared_ptr<IFrame> new_specified_frame;
    if (page_type == PageType::kLeaf) {
      new_specified_frame = std::make_shared<BTreeLeafFrame>(new_typed_frame);
    } else {
      new_specified_frame = std::make_shared<BTreeInternalFrame>(new_typed_frame);
    }
    return {new_frame_id, page->Split(new_specified_frame)};
  }

  void AppendToCorrectPage(std::shared_ptr<ISortedPage> left, std::shared_ptr<ISortedPage> right, Tuple tuple) {
    if (comparator_->Compare(tuple, right->LoadTuple(0)) == std::strong_ordering::less) {
      left->AppendTuple(tuple);
    } else {
      right->AppendTuple(tuple);
    }
  }

  std::vector<PathEntry> GetPath(Tuple tuple) {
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

      for (uint16_t i = internal_page->TupleCount(); i >= 1; --i) {
        auto split_key = internal_page->LoadTuple(i - 1);
        auto result = comparator_->Compare(tuple, split_key);
        if (result != std::strong_ordering::less) {
          page_id_to_explore = DatumLoadInt64(split_key.values.back());
          break;
        }
      }

      if (page_id_to_explore == std::nullopt) {
        page_id_to_explore = internal_frame->GetFirstPage();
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
