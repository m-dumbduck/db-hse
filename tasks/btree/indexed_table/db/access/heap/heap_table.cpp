#include "db/access/heap/heap_table.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>

#include "db/common/macro.h"
#include "db/marshalling/marshaller.h"
#include "db/storage/file.h"
#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"
#include "db/storage/page.h"
#include "db/types/tuple.h"

namespace db {
namespace {

class SlicedFileTableFrameManager : public ITableFrameManager, public IFsmFrameManager {
 public:
  SlicedFileTableFrameManager(std::shared_ptr<SlicedFile> slicer, std::shared_ptr<IFrameProvider> pool,
                              uint16_t table_id)
      : slicer_(slicer), pool_(pool), table_id_(table_id) {}

  uint64_t FrameCount() const override { return slicer_->PageCount(); }

  uint64_t AppendFrame() override {
    uint64_t new_page_id = slicer_->PageCount();
    slicer_->AppendPage();
    return new_page_id;
  }

  void DeleteLastFrame() override {
    if (slicer_->PageCount() > 0) {
      uint64_t last_page = slicer_->PageCount() - 1;
      pool_->Invalidate(FrameId{.table_id = table_id_, .page_id = last_page});
      slicer_->Truncate(last_page);
    }
  }

  std::shared_ptr<IFrame> GetFrame(uint64_t page_id) override {
    return pool_->GetFrame(FrameId{.table_id = table_id_, .page_id = page_id});
  }

 private:
  std::shared_ptr<SlicedFile> slicer_;
  std::shared_ptr<IFrameProvider> pool_;
  uint16_t table_id_;
};

uint64_t HeapPageId(const TupleId& id) {
  uint64_t encoded = 0;
  for (uint8_t byte : id) {
    encoded = (encoded << 8) | byte;
  }
  return encoded >> 16;
}

uint16_t LocalId(const TupleId& id) {
  return ((id[id.size() - 2]) << 8) | id.back();
}

TupleId MakeUnifiedId(uint64_t page_id, uint16_t local_id) {
  TupleId result;
  for (int64_t i = 7; i >= 0; i--) {
    result.push_back((page_id >> (i * 8)) & 255);
  }
  result.push_back(local_id >> 8);
  result.push_back(local_id & 255);
  return result;
}

class Table : public ITable {
 public:
  Table(std::shared_ptr<ITableFrameManager> frame_manager, std::shared_ptr<const Schema> schema,
        std::shared_ptr<IFreeSpaceMap> free_space_map)
      : frame_manager_(std::move(frame_manager)),
        schema_(std::move(schema)),
        free_space_map_(std::move(free_space_map)) {}

  TupleId AppendTuple(const Tuple& tuple) override {
    std::optional<uint32_t> ok_page = FindPageWithFreeSpace(tuple);
    if (!ok_page) {
      ok_page = frame_manager_->FrameCount();
      frame_manager_->AppendFrame();
      free_space_map_->AppendPage();
    }
    auto table_page = MakeTablePage(frame_manager_->GetFrame(ok_page.value()), schema_);
    if (table_page->FreeSpace() < RequiredSpace(tuple)) {
      throw std::runtime_error("tuple too big");
    }
    TupleLocalId local_id = table_page->AppendTuple(tuple);
    free_space_map_->UpdatePageFreeSpace(ok_page.value(), table_page->FreeSpace());
    return MakeUnifiedId(ok_page.value(), local_id);
  }

  void DeleteTuple(const TupleId& id) override {
    auto frame = frame_manager_->GetFrame(HeapPageId(id));
    if (!frame) {
      return;
    }
    auto table_page = MakeTablePage(frame, schema_);
    table_page->DeleteTuple(LocalId(id));
  }

  TupleId UpdateTuple(const TupleId& id, const Tuple& tuple) override {
    auto frame = frame_manager_->GetFrame(HeapPageId(id));
    if (!frame) {
      return id;
    }
    auto table_page = MakeTablePage(frame, schema_);
    std::optional<Tuple> old_tuple = table_page->LoadTuple(LocalId(id));
    if (!old_tuple) {
      return id;
    }
    if (RequiredSpace(tuple) == RequiredSpace(old_tuple.value())) {
      table_page->ReplaceTuple(LocalId(id), tuple);
      return id;
    }
    TupleId new_id = AppendTuple(tuple);
    DeleteTuple(id);
    return new_id;
  }

  std::optional<Tuple> LoadTuple(const TupleId& id) const override {
    auto frame = frame_manager_->GetFrame(HeapPageId(id));
    if (!frame) {
      return std::nullopt;
    }
    auto table_page = MakeTablePage(frame, schema_);
    return table_page->LoadTuple(LocalId(id));
  }

  void Vacuum() override {
    for (uint64_t page_id = 0; page_id < frame_manager_->FrameCount(); page_id++) {
      auto table_page = MakeTablePage(frame_manager_->GetFrame(page_id), schema_);
      table_page->Vacuum();
      free_space_map_->UpdatePageFreeSpace(page_id, table_page->FreeSpace());
    }
    while (frame_manager_->FrameCount() > 0) {
      bool cut = false;
      {
        auto table_page = MakeTablePage(frame_manager_->GetFrame(frame_manager_->FrameCount() - 1), schema_);
        cut = table_page->TupleCount() == 0;
      }
      if (cut) {
        frame_manager_->DeleteLastFrame();
        free_space_map_->RemovePage();
      } else {
        break;
      }
    }
  }

  void VacuumFull() override {
    Vacuum();
    if (frame_manager_->FrameCount() <= 1) {
      return;
    }
    bool stopped = false;
    uint64_t page_extracting_id = frame_manager_->FrameCount() - 1;
    while (!stopped) {
      {
        auto table_page = MakeTablePage(frame_manager_->GetFrame(page_extracting_id), schema_);
        for (int16_t local_id = 0; local_id < table_page->TupleCount(); local_id++) {
          std::optional<Tuple> tuple = table_page->LoadTuple(local_id);
          if (!tuple) {
            continue;
          }
          std::optional<uint64_t> free_space_page_id = FindPageWithFreeSpace(tuple.value());
          if (!free_space_page_id || free_space_page_id.value() >= page_extracting_id) {
            stopped = true;
            break;
          }
          auto page_dest = MakeTablePage(frame_manager_->GetFrame(free_space_page_id.value()), schema_);
          page_dest->AppendTuple(tuple.value());
          table_page->DeleteTuple(local_id);
          free_space_map_->UpdatePageFreeSpace(page_extracting_id, table_page->FreeSpace());
          free_space_map_->UpdatePageFreeSpace(free_space_page_id.value(), page_dest->FreeSpace());
        }
      }
      if (!stopped) {
        frame_manager_->DeleteLastFrame();
        free_space_map_->RemovePage();
      }
      page_extracting_id--;
    }

  }
  class PageStream : public IStream<std::shared_ptr<ITablePage>> {
   public:
    explicit PageStream(std::shared_ptr<ITableFrameManager> frame_manager, std::shared_ptr<const Schema> schema)
        :  index_(-1), frame_manager_(std::move(frame_manager)), schema_(std::move(schema)) {}

    std::optional<std::shared_ptr<ITablePage>> Next() override {
      index_++;
      if (index_ == frame_manager_->FrameCount()) {
        return std::nullopt;
      }
      return MakeTablePage(frame_manager_->GetFrame(index_), schema_);
    }

    uint64_t GetPageId() const {
      return index_;
    }

   private:
    int64_t index_;
    std::shared_ptr<ITableFrameManager> frame_manager_;
    std::shared_ptr<const Schema> schema_;
  };

  class PageScan : public IStream<std::pair<TupleLocalId, Tuple>> {
   public:
    explicit PageScan(std::shared_ptr<ITablePage> page) : page_(page), tuple_count_(page->TupleCount()) {}

    std::optional<std::pair<TupleLocalId, Tuple>> Next() override {
      while (current_tuple_ < tuple_count_) {
        std::optional<Tuple> maybe_tuple = page_->LoadTuple(current_tuple_);
        ++current_tuple_;
        if (maybe_tuple) {
          return std::make_pair(current_tuple_ - 1, std::move(*maybe_tuple));
        }
      }
      return std::nullopt;
    }

   private:
    std::shared_ptr<ITablePage> page_;
    uint64_t tuple_count_ = 0;
    uint64_t current_tuple_ = 0;
  };

  class Scan : public IStream<std::pair<TupleId, Tuple>> {
   public:
    explicit Scan(std::shared_ptr<ITableFrameManager> frame_manager, std::shared_ptr<const Schema> schema)
        : page_stream_(std::make_shared<PageStream>(std::move(frame_manager), std::move(schema))) {
      auto table_page = page_stream_->Next();
      if (!table_page) {
        current_page_scan_ = std::nullopt;
      } else {
        current_page_scan_ = std::make_shared<PageScan>(std::move(table_page.value()));
        pair_ = current_page_scan_.value()->Next();
      }
    }

    std::optional<std::pair<TupleId, Tuple>> Next() override {
      if (!pair_) {
        return std::nullopt;
      }
      std::optional<std::pair<TupleId, Tuple>> result = std::pair<TupleId, Tuple>{
        MakeUnifiedId(page_stream_->GetPageId(), pair_.value().first),
        pair_.value().second
      };
      pair_ = current_page_scan_.value()->Next();
      if (!pair_) {
        std::optional<std::shared_ptr<ITablePage>> page = page_stream_->Next();
        if (!page) {
          pair_ = std::nullopt;
        } else {
          current_page_scan_ = std::make_shared<PageScan>(std::move(page.value()));
          if (current_page_scan_) {
            pair_ = current_page_scan_.value()->Next();
          }
        }
      }
      return result;
    }

   private:
    std::shared_ptr<PageStream> page_stream_;
    std::optional<std::shared_ptr<PageScan>> current_page_scan_;
    std::optional<std::pair<TupleLocalId, Tuple>> pair_;
  };

  friend PageStream;

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeScan() const override {
    return std::make_shared<Scan>(frame_manager_, schema_);
  }

 private:
  std::shared_ptr<ITableFrameManager> frame_manager_;
  std::shared_ptr<const Schema> schema_;
  std::shared_ptr<IFreeSpaceMap> free_space_map_;

  std::optional<uint32_t> FindPageWithFreeSpace(const Tuple& tuple) {
    return free_space_map_->FindPageWithFreeSpace(Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_));
  }

  uint64_t RequiredSpace(const Tuple& tuple) {
    return Marshaller::RequiredSpaceTuple(tuple.values, tuple.is_null, schema_);
  }
};
}  // namespace

std::shared_ptr<ITableFrameManager> MakeTableFrameManager(std::shared_ptr<SlicedFile> slicer,
                                                          std::shared_ptr<IFrameProvider> pool, uint16_t table_id) {
  return std::make_shared<SlicedFileTableFrameManager>(slicer, pool, table_id);
}

std::shared_ptr<ITable> MakeTable(std::shared_ptr<ITableFrameManager> frame_manager,
                                  std::shared_ptr<const Schema> schema, std::shared_ptr<IFreeSpaceMap> free_space_map) {
  return std::make_shared<Table>(std::move(frame_manager), std::move(schema), std::move(free_space_map));
}

}  // namespace db
