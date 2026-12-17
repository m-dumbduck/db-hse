#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>

#include "db/access/heap/heap_table.h"
#include "db/storage/file.h"
#include "db/storage/frame.h"
#include "db/storage/memory_file.h"
#include "db/storage/memory_frame.h"
#include "db/storage/page.h"
#include "db/types/types.h"
#include "gtest/gtest.h"

namespace db {

namespace {

constexpr uint32_t kDefaultPageSize = 4096;
constexpr uint32_t kSmallPageSize = 256;
constexpr uint16_t kTableId = 52;

uint64_t HeapPageId(const TupleId& id) {
  uint64_t encoded = 0;
  for (uint8_t byte : id) {
    encoded = (encoded << 8) | byte;
  }
  return encoded >> 16;
}

class TrivialFreeSpaceMap : public IFreeSpaceMap {
 public:
  std::optional<uint32_t> FindPageWithFreeSpace(uint32_t required_space) const override {
    ++lookups;
    if (candidate_override) {
      return candidate_override;
    }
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
  std::optional<uint32_t> candidate_override;
  mutable uint32_t lookups = 0;
};

TEST(Table, WorksWithOnePage) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kDefaultPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);

  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  constexpr uint32_t kRows = 100;
  std::vector<TupleId> tuple_ids;
  std::vector<Tuple> tuples;
  for (uint16_t i = 0; i < kRows; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString(std::to_string(i))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    TupleId id = table->AppendTuple(tuple);
    tuple_ids.emplace_back(id);
  }

  for (uint16_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> maybe_result = table->LoadTuple(tuple_ids[i]);
    ASSERT_TRUE(maybe_result.has_value()) << "i = " << i;

    Tuple& result = *maybe_result;
    ASSERT_EQ(result.values, tuples[i].values) << "i = " << i;
    ASSERT_EQ(result.is_null.Bytes(), tuples[i].is_null.Bytes()) << "i = " << i;
  }

  ASSERT_FALSE(table->LoadTuple(TupleId(8, 0xff)).has_value());

  constexpr uint32_t kRowToDelete = 7;
  table->DeleteTuple(tuple_ids[kRowToDelete]);

  for (uint16_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> maybe_result = table->LoadTuple(tuple_ids[i]);
    if (i == kRowToDelete) {
      ASSERT_FALSE(maybe_result.has_value()) << "i = " << i;
    } else {
      ASSERT_TRUE(maybe_result.has_value()) << "i = " << i;

      Tuple& result = *maybe_result;
      ASSERT_EQ(result.values, tuples[i].values) << "i = " << i;
      ASSERT_EQ(result.is_null.Bytes(), tuples[i].is_null.Bytes()) << "i = " << i;
    }
  }

  ASSERT_EQ(slicer->PageCount(), 1);
}

TEST(Table, WorksWithMultiplePages) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);  // <- first difference from previous test

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);

  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  constexpr uint32_t kRows = 100;
  std::vector<TupleId> tuple_ids;
  std::vector<Tuple> tuples;
  for (uint16_t i = 0; i < kRows; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString(std::to_string(i))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    TupleId id = table->AppendTuple(tuple);
    tuple_ids.emplace_back(id);
  }

  for (uint16_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> maybe_result = table->LoadTuple(tuple_ids[i]);
    ASSERT_TRUE(maybe_result.has_value()) << "i = " << i;

    Tuple& result = *maybe_result;
    ASSERT_EQ(result.values, tuples[i].values) << "i = " << i;
    ASSERT_EQ(result.is_null.Bytes(), tuples[i].is_null.Bytes()) << "i = " << i;
  }

  ASSERT_FALSE(table->LoadTuple(TupleId(8, 0xff)).has_value());

  constexpr uint32_t kRowToDelete = 7;
  table->DeleteTuple(tuple_ids[kRowToDelete]);

  for (uint16_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> maybe_result = table->LoadTuple(tuple_ids[i]);
    if (i == kRowToDelete) {
      ASSERT_FALSE(maybe_result.has_value()) << "i = " << i;
    } else {
      ASSERT_TRUE(maybe_result.has_value()) << "i = " << i;

      Tuple& result = *maybe_result;
      ASSERT_EQ(result.values, tuples[i].values) << "i = " << i;
      ASSERT_EQ(result.is_null.Bytes(), tuples[i].is_null.Bytes()) << "i = " << i;
    }
  }

  ASSERT_GE(slicer->PageCount(), 7);  // <- second difference from previous test
  ASSERT_LE(slicer->PageCount(), 9);
}

TEST(Table, Vacuum) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  constexpr uint32_t kRows = 100;
  std::vector<TupleId> tuple_ids;
  for (uint16_t i = 0; i < kRows; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString(std::to_string(i))}, .is_null = Bitmask(2)};
    TupleId id = table->AppendTuple(tuple);
    tuple_ids.emplace_back(id);
  }

  uint64_t page_count = slicer->PageCount();
  ASSERT_GE(page_count, 7);
  ASSERT_LE(page_count, 9);

  for (uint32_t i = 0; i < kRows; i += 2) {
    table->DeleteTuple(tuple_ids[i]);
  }

  table->Vacuum();

  ASSERT_EQ(slicer->PageCount(), page_count);
  /*
  for (uint32_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> tuple = table->LoadTuple(tuple_ids[i]);
    if (i % 2 == 0) {
      ASSERT_FALSE(tuple);
    } else {
      ASSERT_TRUE(tuple);
      ASSERT_EQ(DatumLoadInt64(tuple->values[0]), i);
    }
  }
  */
}

TEST(Table, VacuumTruncatesOnlyEmptyTrailingPages) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);
  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto table = MakeTable(MakeTableFrameManager(slicer, frame_provider, kTableId), schema,
                         std::make_shared<TrivialFreeSpaceMap>());

  std::vector<TupleId> tuple_ids;
  for (uint16_t i = 0; i < 100; ++i) {
    tuple_ids.push_back(table->AppendTuple(
        Tuple{.values = {DatumStoreInt64(i), DatumStoreString(std::to_string(i))}, .is_null = Bitmask(2)}));
  }

  uint64_t last_page = HeapPageId(tuple_ids.back());
  ASSERT_GT(last_page, 0);
  for (TupleId id : tuple_ids) {
    if (HeapPageId(id) == last_page) {
      table->DeleteTuple(id);
    }
  }

  table->Vacuum();
  ASSERT_EQ(slicer->PageCount(), last_page);
  /*
  for (TupleId id : tuple_ids) {
    if (HeapPageId(id) < last_page) {
      ASSERT_TRUE(table->LoadTuple(id));
    }
  }
  */
}

TEST(Table, VacuumFullCompactsAcrossPages) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);
  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto table = MakeTable(MakeTableFrameManager(slicer, frame_provider, kTableId), schema,
                         std::make_shared<TrivialFreeSpaceMap>());

  std::vector<TupleId> tuple_ids;
  for (uint16_t i = 0; i < 100; ++i) {
    tuple_ids.push_back(table->AppendTuple(
        Tuple{.values = {DatumStoreInt64(i), DatumStoreString(std::to_string(i))}, .is_null = Bitmask(2)}));
  }
  for (uint32_t i = 0; i < tuple_ids.size(); i += 2) {
    table->DeleteTuple(tuple_ids[i]);
  }

  table->VacuumFull();

  ASSERT_GE(slicer->PageCount(), 3);
  ASSERT_LE(slicer->PageCount(), 5);
  auto scan = table->MakeScan();
  std::set<int64_t> seen;
  while (std::optional<std::pair<TupleId, Tuple>> item = scan->Next()) {
    ASSERT_TRUE(seen.insert(DatumLoadInt64(item->second.values[0])).second) << "duplicate tuple";
  }
  std::set<int64_t> expected;
  for (int64_t i = 1; i < 100; i += 2) {
    expected.insert(i);
  }
  ASSERT_EQ(seen, expected);
}

TEST(Table, Scan) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  constexpr uint32_t kRows = 30;
  std::vector<Tuple> expected_tuples;
  std::vector<TupleId> tuple_ids;

  for (uint16_t i = 0; i < kRows; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString("row_" + std::to_string(i))}, .is_null = Bitmask(2)};
    expected_tuples.emplace_back(tuple);
    TupleId id = table->AppendTuple(tuple);
    tuple_ids.emplace_back(id);
  }

  constexpr uint32_t kDeleteRow1 = 7;
  constexpr uint32_t kDeleteRow2 = 14;

  table->DeleteTuple(tuple_ids[kDeleteRow1]);
  table->DeleteTuple(tuple_ids[kDeleteRow2]);

  auto scan = table->MakeScan();
  std::vector<std::pair<TupleId, Tuple>> scanned_tuples;

  while (auto maybe_tuple = scan->Next()) {
    scanned_tuples.emplace_back(maybe_tuple.value());
  }

  ASSERT_EQ(scanned_tuples.size(), kRows - 2);

  for (const auto& [id, tuple] : scanned_tuples) {
    bool found = false;
    for (size_t i = 0; i < expected_tuples.size(); ++i) {
      if (i != kDeleteRow1 && i != kDeleteRow2 && tuple.values == expected_tuples[i].values) {
        found = true;
        break;
      }
    }
    ASSERT_TRUE(found) << "Scanned tuple not found in expected tuples";
  }
}

TEST(Table, AlreadyInitialized) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kDefaultPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto free_space_map = std::make_shared<TrivialFreeSpaceMap>();
  auto table1 = MakeTable(frame_manager, schema, free_space_map);

  constexpr uint32_t kRows = 15;
  std::vector<TupleId> tuple_ids;
  for (uint16_t i = 0; i < kRows; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString("data_" + std::to_string(i))}, .is_null = Bitmask(2)};
    TupleId id = table1->AppendTuple(tuple);
    tuple_ids.emplace_back(id);
  }

  auto table2 = MakeTable(frame_manager, schema, free_space_map);

  for (uint16_t i = 0; i < kRows; ++i) {
    auto maybe_tuple = table2->LoadTuple(tuple_ids[i]);
    ASSERT_TRUE(maybe_tuple.has_value()) << "i = " << i;

    Tuple& result = *maybe_tuple;
    ASSERT_EQ(DatumLoadInt64(result.values[0]), i);
    ASSERT_EQ(DatumLoadString(result.values[1]), "data_" + std::to_string(i));
  }
}

TEST(Table, NullValues) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kDefaultPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  Bitmask null_mask(2);
  null_mask.Set(0, true);
  null_mask.Set(1, false);

  Tuple tuple{.values = {DatumStoreString("not_null")}, .is_null = null_mask};

  TupleId id = table->AppendTuple(tuple);

  auto maybe_result = table->LoadTuple(id);
  ASSERT_TRUE(maybe_result.has_value());

  Tuple& result = *maybe_result;
  ASSERT_TRUE(result.is_null.Get(0));
  ASSERT_FALSE(result.is_null.Get(1));
}

TEST(Table, DeleteNonExistentTuple) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kDefaultPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  TupleId non_existent_id(8, 0xff);
  ASSERT_NO_THROW(table->DeleteTuple(non_existent_id));

  Tuple tuple{.values = {DatumStoreInt64(42), DatumStoreString("test")}, .is_null = Bitmask(2)};
  TupleId id = table->AppendTuple(tuple);
  ASSERT_TRUE(table->LoadTuple(id).has_value());
}

TEST(Table, LoadNonExistentTuple) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kDefaultPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  auto frame_manager = MakeTableFrameManager(slicer, frame_provider, kTableId);
  auto table = MakeTable(frame_manager, schema, std::make_shared<TrivialFreeSpaceMap>());

  TupleId non_existent_id(8, 0xff);
  ASSERT_FALSE(table->LoadTuple(non_existent_id).has_value());
}

void CheckFreeSpace(const SlicedFile& file, ITableFrameManager& frames, const std::shared_ptr<const Schema>& schema,
                    const TrivialFreeSpaceMap& fsm) {
  ASSERT_EQ(fsm.free_space.size(), file.PageCount());
  for (uint32_t id = 0; id < file.PageCount(); ++id) {
    EXPECT_EQ(fsm.free_space[id], MakeTablePage(frames.GetFrame(id), schema)->FreeSpace());
  }
}

TEST(FreeSpaceMapContract, ReusesVacuumedPageAndTracksTruncation) {
  auto file = std::make_shared<SlicedFile>(kSmallPageSize, std::make_shared<MemoryFile>());
  auto frames = MakeTableFrameManager(file, std::make_shared<FileFrameProvider>(file), kTableId);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString});
  auto fsm = std::make_shared<TrivialFreeSpaceMap>();
  auto table = MakeTable(frames, schema, fsm);
  Tuple tuple{.values = {DatumStoreString(std::string(150, 'x'))}, .is_null = Bitmask(1)};

  const auto first = table->AppendTuple(tuple);
  /* const auto second = */ table->AppendTuple(tuple);
  ASSERT_EQ(file->PageCount(), 2);
  CheckFreeSpace(*file, *frames, schema, *fsm);

  table->DeleteTuple(first);
  CheckFreeSpace(*file, *frames, schema, *fsm);
  table->Vacuum();
  CheckFreeSpace(*file, *frames, schema, *fsm);
  const auto replacement = table->AppendTuple(tuple);
  EXPECT_EQ(HeapPageId(replacement), HeapPageId(first));
  EXPECT_EQ(file->PageCount(), 2);
  EXPECT_GE(fsm->lookups, 3);
  ASSERT_TRUE(table->LoadTuple(replacement));
  EXPECT_EQ(table->LoadTuple(replacement)->values, tuple.values);
  CheckFreeSpace(*file, *frames, schema, *fsm);

  /*
  table->DeleteTuple(second);
  table->Vacuum();
  EXPECT_EQ(file->PageCount(), 1);
  CheckFreeSpace(*file, *frames, schema, *fsm);
  table->DeleteTuple(replacement);
  table->Vacuum();
  EXPECT_EQ(file->PageCount(), 0);
  CheckFreeSpace(*file, *frames, schema, *fsm);
  */
  ASSERT_TRUE(table->LoadTuple(table->AppendTuple(tuple)));
  CheckFreeSpace(*file, *frames, schema, *fsm);
}

TEST(FreeSpaceMapContract, VacuumFullRebuildsMap) {
  auto file = std::make_shared<SlicedFile>(kSmallPageSize, std::make_shared<MemoryFile>());
  auto frames = MakeTableFrameManager(file, std::make_shared<FileFrameProvider>(file), kTableId);
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString});
  auto fsm = std::make_shared<TrivialFreeSpaceMap>();
  auto table = MakeTable(frames, schema, fsm);
  Tuple tuple{.values = {DatumStoreString(std::string(150, 'x'))}, .is_null = Bitmask(1)};

  const auto first = table->AppendTuple(tuple);
  table->AppendTuple(tuple);
  table->DeleteTuple(first);
  table->VacuumFull();
  EXPECT_EQ(file->PageCount(), 1);
  CheckFreeSpace(*file, *frames, schema, *fsm);
  auto scan = table->MakeScan();
  const auto row = scan->Next();
  ASSERT_TRUE(row);
  EXPECT_EQ(row->second.values, tuple.values);
  EXPECT_FALSE(scan->Next());
  scan.reset();
  table->DeleteTuple(row->first);
  table->VacuumFull();
  EXPECT_EQ(file->PageCount(), 0);
  CheckFreeSpace(*file, *frames, schema, *fsm);
  ASSERT_TRUE(table->LoadTuple(table->AppendTuple(tuple)));
  CheckFreeSpace(*file, *frames, schema, *fsm);
}

}  // namespace

}  // namespace db
