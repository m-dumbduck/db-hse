#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "db/access/btree/frame_manager.h"
#include "db/access/heap/heap_table.h"
#include "db/access/indexed_table.h"
#include "db/common/comparator.h"
#include "db/storage/file.h"
#include "db/storage/memory_file.h"
#include "db/storage/memory_frame.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"

namespace db {
namespace {

constexpr uint32_t kPageSize = 256;
constexpr uint16_t kTableId = 1;

class TrivialFreeSpaceMap : public IFreeSpaceMap {
 public:
  std::optional<uint32_t> FindPageWithFreeSpace(uint32_t required_space) const override {
    for (uint32_t id = 0; id < free_space.size(); ++id) {
      if (free_space[id] >= required_space) {
        return id;
      }
    }
    return std::nullopt;
  }

  void UpdatePageFreeSpace(uint32_t page, uint32_t bytes) override { free_space.at(page) = bytes; }
  void AppendPage() override { free_space.push_back(0); }
  void RemovePage() override { free_space.pop_back(); }

  std::vector<uint32_t> free_space;
};

NamedSchema TestSchema() {
  return NamedSchema({Field{.name = "a", .type = type_id::kInt64}, Field{.name = "b", .type = type_id::kString}});
}

Tuple MakeTuple(int64_t a, const std::string& b) {
  return Tuple{.values = {DatumStoreInt64(a), DatumStoreString(b)}, .is_null = Bitmask(2)};
}

Tuple MakeTupleWithNullKey(const std::string& b) {
  Tuple tuple{.values = {DatumStoreString(b)}, .is_null = Bitmask(2)};
  tuple.is_null.Set(0, true);
  return tuple;
}

Tuple MakeKey(int64_t a) { return Tuple{.values = {DatumStoreInt64(a)}, .is_null = Bitmask(1)}; }

std::shared_ptr<ITable> MakeMemoryTable() {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kPageSize, memory_file);
  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(TestSchema().ToUnnamedSchema());
  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  return MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());
}

std::shared_ptr<TupleComparator> MakeAscendingComparator() {
  return std::make_shared<TupleComparator>(std::vector<std::shared_ptr<IDatumComparator>>{
      std::make_shared<Int64Comparator>(), std::make_shared<StringComparator>(false)});
}

std::pair<std::shared_ptr<IBTree>, std::shared_ptr<TupleComparator>> MakeAscendingIndexOnA() {
  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(kPageSize);
  auto physical_schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = MakeAscendingComparator();
  return {MakeBTree(frame_provider, physical_schema, comparator), comparator};
}

std::vector<TupleId> ScanIndexIds(const std::shared_ptr<IBTree>& index) {
  std::vector<TupleId> result;
  auto scan = index->MakeForwardScan(std::nullopt);
  while (std::optional<Tuple> tuple = scan->Next()) {
    result.push_back(TupleIdFromString(DatumLoadString(tuple->values.back())));
  }
  return result;
}

std::vector<TupleId> DrainIds(const std::shared_ptr<IStream<std::pair<TupleId, Tuple>>>& scan) {
  std::vector<TupleId> result;
  while (std::optional<std::pair<TupleId, Tuple>> item = scan->Next()) {
    result.push_back(item->first);
  }
  return result;
}

TEST(IndexedTable, IndexProjectionOrderingAndMutationMaintenance) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  TupleId x2 = table->AppendTuple(MakeTuple(2, "x"));
  TupleId x1 = table->AppendTuple(MakeTuple(1, "x"));
  TupleId null3 = table->AppendTuple(MakeTupleWithNullKey("null"));
  TupleId z4 = table->AppendTuple(MakeTuple(4, "z"));

  // Ascending Int64Comparator sorts NULL keys first.
  EXPECT_EQ(ScanIndexIds(index), (std::vector<TupleId>{null3, x1, x2, z4}));

  table->DeleteTuple(x1);
  EXPECT_EQ(ScanIndexIds(index), (std::vector<TupleId>{null3, x2, z4}));
}

TEST(IndexedTable, MaintainsMultipleIndexes) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index_a, comparator_a] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index_a, comparator_a);

  auto frame_provider = std::make_shared<BTreeMemoryFrameProvider>(kPageSize);
  auto physical_schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString, type_id::kString});
  auto comparator_b = std::make_shared<TupleComparator>(std::vector<std::shared_ptr<IDatumComparator>>{
      std::make_shared<StringComparator>(), std::make_shared<StringComparator>(false)});
  std::shared_ptr<IBTree> index_b = MakeBTree(frame_provider, physical_schema, comparator_b);
  table->AddIndex("b", {1}, index_b, comparator_b);

  TupleId second = table->AppendTuple(MakeTuple(2, "b"));
  TupleId first = table->AppendTuple(MakeTuple(1, "a"));
  EXPECT_EQ(ScanIndexIds(index_a), (std::vector<TupleId>{first, second}));
  EXPECT_EQ(ScanIndexIds(index_b), (std::vector<TupleId>{first, second}));

  table->DeleteTuple(first);
  EXPECT_EQ(ScanIndexIds(index_a), (std::vector<TupleId>{second}));
  EXPECT_EQ(ScanIndexIds(index_b), (std::vector<TupleId>{second}));
}

TEST(IndexedTable, UpdatesTupleInPlaceAndMaintainsOnlyChangedIndexKeys) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  TupleId first = table->AppendTuple(MakeTuple(1, "old"));
  TupleId second = table->AppendTuple(MakeTuple(2, "two"));
  EXPECT_EQ(ScanIndexIds(index), (std::vector<TupleId>{first, second}));

  EXPECT_EQ(table->UpdateTuple(first, MakeTuple(1, "new")), first);
  EXPECT_EQ(table->LoadTuple(first), MakeTuple(1, "new"));
  EXPECT_EQ(ScanIndexIds(index), (std::vector<TupleId>{first, second}));

  EXPECT_EQ(table->UpdateTuple(first, MakeTuple(3, "new")), first);
  EXPECT_EQ(ScanIndexIds(index), (std::vector<TupleId>{second, first}));
}

TEST(IndexedTable, FailedRelocationPreservesRowAndIndex) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  Tuple original = MakeTuple(1, "small");
  TupleId id = table->AppendTuple(original);

  EXPECT_THROW(table->UpdateTuple(id, MakeTuple(1, std::string(5000, 'x'))), std::runtime_error);
  EXPECT_EQ(table->LoadTuple(id), original);
  EXPECT_EQ(ScanIndexIds(index), (std::vector<TupleId>{id}));
}

TEST(IndexedTable, ForwardScanRespectsLowerBoundAndSkipsNullKeys) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  TupleId null_row = table->AppendTuple(MakeTupleWithNullKey("null"));
  TupleId one = table->AppendTuple(MakeTuple(1, "one"));
  TupleId two = table->AppendTuple(MakeTuple(2, "two"));
  TupleId three = table->AppendTuple(MakeTuple(3, "three"));

  // Unbounded forward scans are not filtered for NULL keys: they resolve every index entry,
  // including the NULL-keyed one, which an ascending comparator sorts first.
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", std::nullopt)),
            (std::vector<TupleId>{null_row, one, two, three}));
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", MakeKey(2))), (std::vector<TupleId>{two, three}));
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", MakeKey(4))), (std::vector<TupleId>{}));
}

TEST(IndexedTable, ForwardScanRespectsUpperBoundAndEqualBoundsLookUpByKey) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  table->AppendTuple(MakeTupleWithNullKey("null"));
  TupleId one = table->AppendTuple(MakeTuple(1, "one"));
  TupleId two = table->AppendTuple(MakeTuple(2, "two"));
  table->AppendTuple(MakeTuple(3, "three"));

  // Any bound (even upper-only) makes the scan a bounded one, and NULL keys are excluded from
  // bounded scans regardless of which side the bound is on: a NULL key isn't comparable to a bound
  // at all, so it can't be reasoned about as inside or outside of it (same three-valued-logic
  // convention SQL itself uses for NULL comparisons).
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", std::nullopt, MakeKey(2))), (std::vector<TupleId>{one, two}));
  // Equal lower and upper bounds perform an exact-key lookup: the Postgres-style
  // equality-as-a-range-scan-with-equal-endpoints convention.
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", MakeKey(2), MakeKey(2))), (std::vector<TupleId>{two}));
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", MakeKey(1), MakeKey(2))), (std::vector<TupleId>{one, two}));
  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", MakeKey(5), MakeKey(5))), (std::vector<TupleId>{}));
}

TEST(IndexedTable, BackwardScanRespectsUpperBoundAndSkipsNullKeys) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  TupleId null_row = table->AppendTuple(MakeTupleWithNullKey("null"));
  TupleId one = table->AppendTuple(MakeTuple(1, "one"));
  TupleId two = table->AppendTuple(MakeTuple(2, "two"));
  TupleId three = table->AppendTuple(MakeTuple(3, "three"));

  // Unbounded backward scans are not filtered for NULL keys either: the NULL-keyed entry, sorting
  // first among ascending keys, is the last one a backward scan resolves.
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", std::nullopt)),
            (std::vector<TupleId>{three, two, one, null_row}));
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", MakeKey(2))), (std::vector<TupleId>{two, one}));
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", MakeKey(0))), (std::vector<TupleId>{}));
}

TEST(IndexedTable, BackwardScanRespectsLowerBoundAndEqualBoundsLookUpByKey) {
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(MakeMemoryTable());
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  table->AppendTuple(MakeTupleWithNullKey("null"));
  TupleId one = table->AppendTuple(MakeTuple(1, "one"));
  TupleId two = table->AppendTuple(MakeTuple(2, "two"));
  TupleId three = table->AppendTuple(MakeTuple(3, "three"));

  // A lower bound alone stops the backward scan early but still starts from the end.
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", std::nullopt, MakeKey(2))), (std::vector<TupleId>{three, two}));
  // Equal lower and upper bounds perform an exact-key lookup, same as for a forward scan.
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", MakeKey(2), MakeKey(2))), (std::vector<TupleId>{two}));
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", MakeKey(3), MakeKey(1))),
            (std::vector<TupleId>{three, two, one}));
}

TEST(IndexedTable, IndexScanSkipsConcurrentlyDeletedRows) {
  std::shared_ptr<ITable> raw_table = MakeMemoryTable();
  std::shared_ptr<IIndexedTable> table = MakeIndexedTable(raw_table);
  auto [index, comparator] = MakeAscendingIndexOnA();
  table->AddIndex("a", {0}, index, comparator);

  TupleId one = table->AppendTuple(MakeTuple(1, "one"));
  TupleId two = table->AppendTuple(MakeTuple(2, "two"));
  TupleId three = table->AppendTuple(MakeTuple(3, "three"));

  // Delete the row on the underlying storage directly, bypassing index maintenance: the index
  // still has an entry pointing at `two`, but the row itself is gone.
  raw_table->DeleteTuple(two);

  EXPECT_EQ(DrainIds(table->MakeIndexForwardScan("a", std::nullopt)), (std::vector<TupleId>{one, three}));
  EXPECT_EQ(DrainIds(table->MakeIndexBackwardScan("a", std::nullopt)), (std::vector<TupleId>{three, one}));
}

}  // namespace
}  // namespace db
