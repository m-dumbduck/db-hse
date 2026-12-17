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

class Table : public ITable {
 public:
  Table(std::shared_ptr<ITableFrameManager> frame_manager, std::shared_ptr<const Schema> schema,
        std::shared_ptr<IFreeSpaceMap> free_space_map)
      : frame_manager_(std::move(frame_manager)),
        schema_(std::move(schema)),
        free_space_map_(std::move(free_space_map)) {}

  TupleId AppendTuple(const Tuple& tuple) override { THROW_NOT_IMPLEMENTED; }

  void DeleteTuple(const TupleId& id) override { THROW_NOT_IMPLEMENTED; }

  std::optional<Tuple> LoadTuple(const TupleId& id) const override { THROW_NOT_IMPLEMENTED; }

  void Vacuum() override { THROW_NOT_IMPLEMENTED; }

  void VacuumFull() override { THROW_NOT_IMPLEMENTED; }

  class PageStream : public IStream<std::shared_ptr<ITablePage>> {
   public:
    explicit PageStream(std::shared_ptr<ITableFrameManager> frame_manager, std::shared_ptr<const Schema> schema)
        : frame_manager_(std::move(frame_manager)), schema_(std::move(schema)) {}

    std::optional<std::shared_ptr<ITablePage>> Next() override { THROW_NOT_IMPLEMENTED; }

   private:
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
        : page_stream_(std::make_shared<PageStream>(std::move(frame_manager), std::move(schema))) {}

    std::optional<std::pair<TupleId, Tuple>> Next() override { THROW_NOT_IMPLEMENTED; }

   private:
    std::shared_ptr<PageStream> page_stream_;
    std::shared_ptr<PageScan> current_page_scan_;
  };

  friend PageStream;

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeScan() const override {
    return std::make_shared<Scan>(frame_manager_, schema_);
  }

 private:
  std::shared_ptr<ITableFrameManager> frame_manager_;
  std::shared_ptr<const Schema> schema_;
  std::shared_ptr<IFreeSpaceMap> free_space_map_;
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
