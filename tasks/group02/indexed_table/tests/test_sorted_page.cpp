#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "db/access/btree/sorted_page.h"
#include "db/common/comparator.h"
#include "db/storage/memory_frame.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"

namespace db {

namespace {

constexpr uint16_t kDefaultPageSize = 4096;

TEST(SortedPage, BasicOperationsTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  ASSERT_EQ(page->TupleCount(), 0);
  ASSERT_GT(page->FreeSpace(), kDefaultPageSize - 100);

  std::vector<Tuple> tuples;
  std::vector<int64_t> values = {5, 2, 8, 1, 9, 3, 7, 0, 4, 6};

  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val), DatumStoreString("str" + std::to_string(val))}, .is_null = Bitmask(2)};
    tuples.emplace_back(tuple);
    page->AppendTuple(tuple);
    ASSERT_EQ(page->TupleCount(), tuples.size()) << "Failed to append tuple with value " << val;
  }

  ASSERT_EQ(page->TupleCount(), values.size());

  std::vector<int64_t> expected_order = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
  for (size_t i = 0; i < expected_order.size(); ++i) {
    Tuple result = page->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), expected_order[i]) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, DeleteAndReloadTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {5, 2, 8, 1, 9};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 5);

  page->DeleteTuple(2);

  ASSERT_EQ(page->TupleCount(), 4);

  Tuple remaining_tuple = page->LoadTuple(1);
  ASSERT_EQ(DatumLoadInt64(remaining_tuple.values[0]), 2);

  ASSERT_EQ(page->TupleCount(), 4);
}

TEST(SortedPage, StringSortingTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<StringComparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<std::string> strings = {"zebra", "apple", "banana", "cat", "dog"};
  for (const std::string& str : strings) {
    Tuple tuple{.values = {DatumStoreString(str)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 5);

  std::vector<std::string> expected_order = {"apple", "banana", "cat", "dog", "zebra"};
  for (size_t i = 0; i < expected_order.size(); ++i) {
    Tuple result = page->LoadTuple(i);
    ASSERT_EQ(DatumLoadString(result.values[0]), expected_order[i]) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, FreeSpaceTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  uint16_t initial_free_space = page->FreeSpace();
  ASSERT_GT(initial_free_space, 0);

  Tuple tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)};
  page->AppendTuple(tuple);

  uint16_t after_insert_free_space = page->FreeSpace();
  ASSERT_LT(after_insert_free_space, initial_free_space);
  ASSERT_GT(after_insert_free_space, 0);
}

TEST(SortedPage, MergePagesTest) {
  auto frame1 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto frame2 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto frame3 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  auto page1 = MakeSortedPage(frame1, schema, comparator);
  auto page2 = MakeSortedPage(frame2, schema, comparator);
  auto page3 = MakeSortedPage(frame3, schema, comparator);

  std::vector<int64_t> values1 = {1, 3, 5};
  for (int64_t val : values1) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page1->AppendTuple(tuple);
  }

  std::vector<int64_t> values2 = {2, 4, 6};
  for (int64_t val : values2) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page2->AppendTuple(tuple);
  }

  page1->Merge(page2);
  auto merged_page = page1;

  ASSERT_EQ(merged_page->TupleCount(), 6);

  std::vector<int64_t> expected_order = {1, 2, 3, 4, 5, 6};
  for (size_t i = 0; i < expected_order.size(); ++i) {
    Tuple result = merged_page->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), expected_order[i]) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, SplitPageTest) {
  auto frame1 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto frame2 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame1, schema, comparator);
  std::shared_ptr<ISortedPage> empty_page = MakeSortedPage(frame2, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3, 4, 5, 6};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 6);
  ASSERT_EQ(empty_page->TupleCount(), 0);

  auto page2 = page->Split(frame2);
  auto page1 = page;

  ASSERT_EQ(page1->TupleCount(), 3);
  for (size_t i = 0; i < 3; ++i) {
    Tuple result = page1->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), i + 1) << "Tuple at position " << i << " has wrong value";
  }

  ASSERT_EQ(page2->TupleCount(), 3);
  for (size_t i = 0; i < 3; ++i) {
    Tuple result = page2->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), i + 4) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, NullValuesTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  Bitmask null_bitmask(1);
  null_bitmask.Set(0, true);

  Tuple null_tuple{.values = {}, .is_null = null_bitmask};
  Tuple normal_tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)};

  page->AppendTuple(null_tuple);
  page->AppendTuple(normal_tuple);

  ASSERT_EQ(page->TupleCount(), 2);

  Tuple first_tuple = page->LoadTuple(0);
  ASSERT_TRUE(first_tuple.is_null.Get(0)) << "First tuple should be null";

  Tuple second_tuple = page->LoadTuple(1);
  ASSERT_FALSE(second_tuple.is_null.Get(0)) << "Second tuple should not be null";
  ASSERT_EQ(DatumLoadInt64(second_tuple.values[0]), 42);
}

TEST(SortedPage, OutOfBoundsTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  Tuple tuple{.values = {DatumStoreInt64(42)}, .is_null = Bitmask(1)};
  page->AppendTuple(tuple);

  ASSERT_ANY_THROW(page->LoadTuple(1)) << "Should not be able to load tuple beyond end";
}

TEST(SortedPage, ShiftTuplesLeftTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3, 4, 5};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 5);

  page->DeleteTuple(2);

  ASSERT_EQ(page->TupleCount(), 4);

  std::vector<int64_t> expected_values = {1, 2, 4, 5};
  for (size_t i = 0; i < expected_values.size(); ++i) {
    Tuple result = page->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), expected_values[i]) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, DeleteMultipleTuplesTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3, 4, 5, 6, 7, 8};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 8);

  page->DeleteTuple(5);
  ASSERT_EQ(page->TupleCount(), 7);

  page->DeleteTuple(3);
  ASSERT_EQ(page->TupleCount(), 6);

  page->DeleteTuple(1);
  ASSERT_EQ(page->TupleCount(), 5);

  std::vector<int64_t> expected_values = {1, 3, 5, 7, 8};
  for (size_t i = 0; i < expected_values.size(); ++i) {
    Tuple result = page->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), expected_values[i]) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, DeleteFirstTupleTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3, 4, 5};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 5);

  page->DeleteTuple(0);

  ASSERT_EQ(page->TupleCount(), 4);

  std::vector<int64_t> expected_values = {2, 3, 4, 5};
  for (size_t i = 0; i < expected_values.size(); ++i) {
    Tuple result = page->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), expected_values[i]) << "Tuple at position " << i << " has wrong value";
  }
}

TEST(SortedPage, DeleteLastTupleTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3, 4, 5};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 5);

  page->DeleteTuple(4);

  ASSERT_EQ(page->TupleCount(), 4);

  std::vector<int64_t> expected_values = {1, 2, 3, 4};
  for (size_t i = 0; i < expected_values.size(); ++i) {
    Tuple result = page->LoadTuple(i);
    ASSERT_EQ(DatumLoadInt64(result.values[0]), expected_values[i]) << "Tuple at position " << i << " has wrong value";
  }

  ASSERT_ANY_THROW(page->LoadTuple(4)) << "Deleted tuple should not be accessible";
}

TEST(SortedPage, DeleteAllTuplesTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 3);

  page->DeleteTuple(0);
  ASSERT_EQ(page->TupleCount(), 2);

  page->DeleteTuple(0);
  ASSERT_EQ(page->TupleCount(), 1);

  page->DeleteTuple(0);
  ASSERT_EQ(page->TupleCount(), 0);

  ASSERT_ANY_THROW(page->LoadTuple(0)) << "No tuples should be accessible after deleting all";
}

TEST(SortedPage, DeleteAndReinsertTest) {
  auto frame = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
  auto comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});

  std::shared_ptr<ISortedPage> page = MakeSortedPage(frame, schema, comparator);

  std::vector<int64_t> values = {1, 2, 3, 4, 5};
  for (int64_t val : values) {
    Tuple tuple{.values = {DatumStoreInt64(val)}, .is_null = Bitmask(1)};
    page->AppendTuple(tuple);
  }

  ASSERT_EQ(page->TupleCount(), 5);

  for (uint32_t i = 0; i < 1000; ++i) {
    uint32_t free_space_before = page->FreeSpace();

    page->DeleteTuple(2);
    ASSERT_EQ(page->TupleCount(), 4) << "i = " << i;

    uint32_t free_space_inter = page->FreeSpace();
    ASSERT_LT(free_space_before, free_space_inter) << "i = " << i;

    Tuple new_tuple{.values = {DatumStoreInt64(3)}, .is_null = Bitmask(1)};
    page->AppendTuple(new_tuple);

    ASSERT_EQ(page->TupleCount(), 5) << "i = " << i;

    uint32_t free_space_after = page->FreeSpace();
    ASSERT_EQ(free_space_before, free_space_after) << "i = " << i;
  }
}

TEST(SortedPage, SplitFreeSpaceReuseTest) {
  auto frame1 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  auto comparator = std::make_shared<TupleComparator>(std::vector<std::shared_ptr<IDatumComparator>>{
      std::make_shared<Int64Comparator>(), std::make_shared<StringComparator>()});

  auto page1 = MakeSortedPage(frame1, schema, comparator);

  std::vector<Tuple> tuples;

  for (int i = 0; i < 10; ++i) {
    int64_t val = i + 1;
    Tuple tuple{.values = {DatumStoreInt64(val), DatumStoreString("str" + std::to_string(val))}, .is_null = Bitmask(2)};
    tuples.emplace_back(std::move(tuple));
  }

  for (const auto& tuple : tuples) {
    page1->AppendTuple(tuple);
  }

  for (int iter = 0; iter < 100; ++iter) {
    auto frame2 = std::make_shared<MemoryFrame>(std::vector<uint8_t>(kDefaultPageSize, 0));
    page1->Split(frame2);

    ASSERT_EQ(page1->TupleCount(), 5) << "iter = " << iter;

    for (int i = 5; i < 10; ++i) {
      page1->AppendTuple(tuples[i]);
    }
  }
}

}  // namespace

}  // namespace db
