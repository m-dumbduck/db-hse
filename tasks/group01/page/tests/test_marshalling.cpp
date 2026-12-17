#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "db/marshalling/marshaller.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "gtest/gtest.h"

namespace db {

namespace {

TEST(Marshalling, Int64) {
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kInt64});

  Bitmask is_null(2);
  std::vector<Datum> values_to_write;
  values_to_write.emplace_back(DatumStoreInt64(42));
  values_to_write.emplace_back(DatumStoreInt64(52));

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 2);

  EXPECT_EQ(DatumLoadInt64(values_read[0]), 42);
  EXPECT_EQ(DatumLoadInt64(values_read[1]), 52);
}

TEST(Marshalling, String) {
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString, type_id::kString});

  Bitmask is_null(2);
  std::vector<Datum> values_to_write;
  values_to_write.emplace_back(DatumStoreString("abc"));
  values_to_write.emplace_back(DatumStoreString("qwe"));

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 2);

  EXPECT_EQ(DatumLoadString(values_read[0]), "abc");
  EXPECT_EQ(DatumLoadString(values_read[1]), "qwe");
}

TEST(Marshalling, NullValues) {
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});

  std::vector<Datum> values_to_write;
  Bitmask is_null(2);
  is_null.Set(0, true);
  values_to_write.emplace_back(DatumStoreString("test"));

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 1);

  EXPECT_EQ(DatumLoadString(values_read[0]), "test");
}

TEST(Marshalling, EmptyString) {
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString});

  Bitmask is_null(1);
  std::vector<Datum> values_to_write;
  values_to_write.emplace_back(DatumStoreString(""));

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 1);

  EXPECT_EQ(DatumLoadString(values_read[0]), "");
}

TEST(Marshalling, MinMaxInt64) {
  auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kInt64});

  Bitmask is_null(2);
  std::vector<Datum> values_to_write;
  values_to_write.emplace_back(DatumStoreInt64(std::numeric_limits<int64_t>::min()));
  values_to_write.emplace_back(DatumStoreInt64(std::numeric_limits<int64_t>::max()));

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 2);

  EXPECT_EQ(DatumLoadInt64(values_read[0]), std::numeric_limits<int64_t>::min());
  EXPECT_EQ(DatumLoadInt64(values_read[1]), std::numeric_limits<int64_t>::max());
}

TEST(Marshalling, MixedTypes) {
  auto schema = std::make_shared<const Schema>(
      std::vector<TypeId>{type_id::kInt64, type_id::kString, type_id::kString, type_id::kInt64});

  Bitmask is_null(4);
  std::vector<Datum> values_to_write;
  values_to_write.emplace_back(DatumStoreInt64(123));
  values_to_write.emplace_back(DatumStoreString("mixed"));
  is_null.Set(2, true);
  values_to_write.emplace_back(DatumStoreInt64(456));

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 3);

  EXPECT_EQ(DatumLoadInt64(values_read[0]), 123);
  EXPECT_EQ(DatumLoadString(values_read[1]), "mixed");
  EXPECT_EQ(DatumLoadInt64(values_read[2]), 456);
}

TEST(Marshalling, AllNullValues) {
  auto schema = std::make_shared<const Schema>(
      std::vector<TypeId>{type_id::kInt64, type_id::kString, type_id::kString, type_id::kInt64});

  Bitmask is_null(4);
  std::vector<Datum> values_to_write;
  is_null.Set(0, true);
  is_null.Set(1, true);
  is_null.Set(2, true);
  is_null.Set(3, true);

  uint8_t buffer[256];
  uint32_t bytes_written = Marshaller::StoreTuple(values_to_write, is_null, schema, buffer);
  EXPECT_EQ(bytes_written, Marshaller::RequiredSpaceTuple(values_to_write, is_null, schema));

  Tuple tuple_read = Marshaller::LoadTuple(schema, buffer);

  ASSERT_EQ(tuple_read.is_null.Bytes(), is_null.Bytes());

  const std::vector<Datum>& values_read = tuple_read.values;
  ASSERT_EQ(values_read.size(), 0);
}

TEST(Marshalling, SpaceCalculation) {
  {
    std::vector<Datum> values = {DatumStoreInt64(42)};
    auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64});
    Bitmask is_null(1);

    // 1 byte bitmask + 8 bytes int64
    EXPECT_EQ(Marshaller::RequiredSpaceTuple(values, is_null, schema), 9);
  }
  {
    std::vector<Datum> values = {DatumStoreString("i-am-test-string")};
    auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kString});
    Bitmask is_null(1);

    // 1 byte bitmask + 4 bytes length + 16 bytes string
    EXPECT_EQ(Marshaller::RequiredSpaceTuple(values, is_null, schema), 21);
  }
  {
    std::vector<Datum> values = {DatumStoreInt64(42), DatumStoreString("test")};
    auto schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
    Bitmask is_null(2);

    // 1 byte bitmask + 8 bytes int64 + 4 bytes length + 4 bytes string
    EXPECT_EQ(Marshaller::RequiredSpaceTuple(values, is_null, schema), 17);
  }
  {
    std::vector<Datum> values = {};
    auto schema = std::make_shared<const Schema>(std::vector<TypeId>(9, type_id::kInt64));
    Bitmask is_null(9);
    for (int i = 0; i < 9; ++i) {
      is_null.Set(i, true);
    }

    // 2 byte bitmask
    EXPECT_EQ(Marshaller::RequiredSpaceTuple(values, is_null, schema), 2);
  }
}

}  // namespace

}  // namespace db
