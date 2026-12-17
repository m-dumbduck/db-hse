#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "db/storage/memory_frame.h"
#include "db/storage/page.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"

namespace db {

namespace {

constexpr uint32_t kDefaultPageSize = 4096;

TEST(Page, MultipleOperationsTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));

  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

  constexpr uint32_t kRows = 10;
  std::vector<TupleLocalId> tuple_ids;
  std::vector<Tuple> tuples;
  for (uint16_t i = 0; i < kRows; ++i) {
    Tuple tuple{.values = {DatumStoreInt64(i), DatumStoreString(std::to_string(i))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    TupleLocalId id = page->AppendTuple(tuple);
    ASSERT_EQ(id, i) << "i = " << i;
  }

  ASSERT_EQ(page->TupleCount(), kRows);

  for (uint16_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> maybe_result = page->LoadTuple(i);
    ASSERT_TRUE(maybe_result.has_value()) << "i = " << i;

    Tuple& result = *maybe_result;
    ASSERT_EQ(result.values, tuples[i].values) << "i = " << i;
    ASSERT_EQ(result.is_null.Bytes(), tuples[i].is_null.Bytes()) << "i = " << i;
  }

  ASSERT_FALSE(page->LoadTuple(kRows).has_value());

  constexpr uint32_t kRowToDelete = 7;
  page->DeleteTuple(kRowToDelete);

  for (uint16_t i = 0; i < kRows; ++i) {
    std::optional<Tuple> maybe_result = page->LoadTuple(i);
    if (i == kRowToDelete) {
      ASSERT_FALSE(maybe_result.has_value()) << "i = " << i;
    } else {
      ASSERT_TRUE(maybe_result.has_value()) << "i = " << i;

      Tuple& result = *maybe_result;
      ASSERT_EQ(result.values, tuples[i].values) << "i = " << i;
      ASSERT_EQ(result.is_null.Bytes(), tuples[i].is_null.Bytes()) << "i = " << i;
    }
  }

  ASSERT_EQ(page->TupleCount(), kRows);

  Tuple tuple{.values = {DatumStoreInt64(kRows), DatumStoreString(std::to_string(kRows))}, .is_null = Bitmask(2)};
  tuples.emplace_back(tuple);
  TupleLocalId id = page->AppendTuple(tuple);
  ASSERT_EQ(id, kRowToDelete);

  ASSERT_EQ(page->TupleCount(), kRows);

  uint32_t old_free_space = page->FreeSpace();
  page->Vacuum();

  uint32_t new_free_space = page->FreeSpace();
  ASSERT_LT(old_free_space, new_free_space);

  ASSERT_EQ(page->TupleCount(), kRows);
  /*
  ASSERT_EQ(page->LoadTuple(kRowToDelete), tuple);
  */
}

TEST(Page, HeaderSizeTest) {
  // 8 byte Header allowed, but 16-byte preferred
  constexpr uint32_t kHeaderSize = 16;

  auto frame =
      std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(
      std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto page = MakeTablePage(frame, schema);

  EXPECT_LE(kDefaultPageSize - page->FreeSpace(), kHeaderSize);
}

TEST(Page, NullValues) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

  Bitmask null_mask(2);
  null_mask.Set(0, true);
  null_mask.Set(1, false);

  Tuple tuple{.values = {DatumStoreString("not_null")}, .is_null = null_mask};

  TupleLocalId id = page->AppendTuple(tuple);
  ASSERT_EQ(id, 0);

  auto maybe_result = page->LoadTuple(id);
  ASSERT_TRUE(maybe_result.has_value());

  Tuple& result = *maybe_result;
  ASSERT_TRUE(result.is_null.Get(0));
  ASSERT_FALSE(result.is_null.Get(1));

  ASSERT_EQ(DatumLoadString(result.values[0]), "not_null");
}

TEST(Page, AlreadyInitialized) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  Bitmask null_mask(2);
  null_mask.Set(0, true);
  null_mask.Set(1, false);

  Tuple tuple{.values = {DatumStoreString("not_null")}, .is_null = null_mask};

  {
    std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

    TupleLocalId id = page->AppendTuple(tuple);
    ASSERT_EQ(id, 0);
  }
  {
    std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

    auto maybe_result = page->LoadTuple(0);
    ASSERT_TRUE(maybe_result.has_value());

    Tuple& result = *maybe_result;
    ASSERT_TRUE(result.is_null.Get(0));
    ASSERT_FALSE(result.is_null.Get(1));

    ASSERT_EQ(DatumLoadString(result.values[0]), "not_null");
  }
}

TEST(Page, EdgeCases) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

  Tuple empty_string_tuple{.values = {DatumStoreInt64(1), DatumStoreString("")}, .is_null = Bitmask(2)};
  TupleLocalId id1 = page->AppendTuple(empty_string_tuple);
  ASSERT_EQ(id1, 0);

  auto result1 = page->LoadTuple(id1);
  ASSERT_TRUE(result1.has_value());
  ASSERT_EQ(DatumLoadString(result1->values[1]), "");

  std::string large_string(500, 'x');
  Tuple large_string_tuple{.values = {DatumStoreInt64(2), DatumStoreString(large_string)}, .is_null = Bitmask(2)};
  TupleLocalId id2 = page->AppendTuple(large_string_tuple);
  ASSERT_EQ(id2, 1);

  auto result2 = page->LoadTuple(id2);
  ASSERT_TRUE(result2.has_value());
  ASSERT_EQ(DatumLoadString(result2->values[1]), large_string);

  Tuple boundary_tuple{.values = {DatumStoreInt64(std::numeric_limits<int64_t>::max()), DatumStoreString("boundary")},
                       .is_null = Bitmask(2)};
  TupleLocalId id3 = page->AppendTuple(boundary_tuple);
  ASSERT_EQ(id3, 2);

  auto result3 = page->LoadTuple(id3);
  ASSERT_TRUE(result3.has_value());
  ASSERT_EQ(DatumLoadInt64(result3->values[0]), std::numeric_limits<int64_t>::max());
}

TEST(Page, DeleteNonExistentTuple) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

  ASSERT_NO_THROW(page->DeleteTuple(9999));

  Tuple tuple{.values = {DatumStoreInt64(42), DatumStoreString("test")}, .is_null = Bitmask(2)};
  TupleLocalId id = page->AppendTuple(tuple);
  ASSERT_EQ(id, 0);
  ASSERT_TRUE(page->LoadTuple(id).has_value());
}

TEST(Page, LoadNonExistentTuple) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

  ASSERT_FALSE(page->LoadTuple(999).has_value());
}

TEST(Page, MultipleDataTypes) {
  std::vector<std::vector<TypeId>> type_combinations = {
      {type_id::kInt64},
      {type_id::kString},
      {type_id::kInt64, type_id::kInt64},
      {type_id::kString, type_id::kString},
      {type_id::kInt64, type_id::kString, type_id::kInt64},
  };

  for (size_t combination_id = 0; combination_id < type_combinations.size(); ++combination_id) {
    auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));

    const auto& types = type_combinations[combination_id];
    auto schema = std::make_shared<const Schema>(types);
    auto page = MakeTablePage(frame, schema);

    std::vector<Datum> values;
    for (size_t i = 0; i < types.size(); ++i) {
      if (types[i] == type_id::kInt64) {
        values.emplace_back(DatumStoreInt64(i));
      } else {
        values.emplace_back(DatumStoreString("str_" + std::to_string(i)));
      }
    }

    Tuple tuple{.values = values, .is_null = Bitmask(types.size())};
    TupleLocalId id = page->AppendTuple(tuple);
    ASSERT_EQ(id, 0);

    auto result = page->LoadTuple(id);
    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->values.size(), types.size());
  }
}

TEST(Page, IsDirtyTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));

  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::shared_ptr<ITablePage> page = MakeTablePage(frame, schema);

  ASSERT_FALSE(frame->is_dirty_);

  Tuple tuple{.values = {DatumStoreInt64(42), DatumStoreString("test")}, .is_null = Bitmask(2)};
  page->AppendTuple(tuple);
  ASSERT_TRUE(frame->is_dirty_);

  frame->is_dirty_ = false;

  page->DeleteTuple(0);
  ASSERT_TRUE(frame->is_dirty_);

  frame->is_dirty_ = false;

  page->LoadTuple(0);
  ASSERT_FALSE(frame->is_dirty_);

  page->TupleCount();
  ASSERT_FALSE(frame->is_dirty_);

  page->FreeSpace();
  ASSERT_FALSE(frame->is_dirty_);
}

}  // namespace

}  // namespace db
