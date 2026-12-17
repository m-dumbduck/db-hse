#include "db/marshalling/marshaller.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "db/common/macro.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db {
namespace {

constexpr uint32_t kInt64Size = 8;
constexpr uint32_t kStringSizeSize = 4;

}  // namespace

uint32_t Marshaller::RequiredSpace(const Datum& value, TypeId type) {
  if (type == type_id::kInt64) {
    return kInt64Size;
  } else {
    return std::get<std::string>(value).size() + kStringSizeSize;
  }
}

uint32_t Marshaller::Store(const Datum& value, uint8_t* buf, TypeId type) {
  if (type == type_id::kInt64) {
    std::memcpy(buf, &std::get<int64_t>(value), kInt64Size);
    return kInt64Size;
  } else {
    const std::string& str = std::get<std::string>(value);
    uint32_t str_size = str.size();
    std::memcpy(buf, &str_size, kStringSizeSize);
    std::memcpy(buf + kStringSizeSize, str.data(), str_size);
    return str_size + kStringSizeSize;
  }
}

std::pair<Datum, uint32_t> Marshaller::Load(const uint8_t* buf, TypeId type) {
  if (type == type_id::kInt64) {
    int64_t value = 0;
    std::memcpy(&value, buf, kInt64Size);
    return {DatumStoreInt64(value), kInt64Size};
  } else {
    uint32_t str_size;
    std::memcpy(&str_size, buf, kStringSizeSize);
    std::string value;
    value.resize(str_size);
    std::memcpy(value.data(), buf + kStringSizeSize, str_size);
    return {DatumStoreString(value), kStringSizeSize + str_size};
  }
}

uint32_t Marshaller::RequiredSpaceTuple(const std::vector<Datum>& values, const Bitmask& is_null,
                                        std::shared_ptr<const Schema> schema) {
  uint32_t result = is_null.SizeInBytes();
  size_t current_datum = 0;
  for (size_t i = 0; i < schema->Size(); i++) {
    if (!is_null.Get(i)) {
      result += RequiredSpace(values[current_datum], schema->GetType(i));
      current_datum++;
    }
  }
  return result;
}

uint32_t Marshaller::StoreTuple(const std::vector<Datum>& values, const Bitmask& is_null,
                                std::shared_ptr<const Schema> schema, uint8_t* buffer) {
  uint32_t is_null_size = is_null.SizeInBytes();
  std::memcpy(buffer, is_null.Bytes().data(), is_null_size);
  uint32_t size = is_null_size;
  size_t current_datum = 0;
  for (size_t i = 0; i < schema->Size(); i++) {
    if (!is_null.Get(i)) {
      size += Store(values[current_datum], buffer + size, schema->GetType(i));
      current_datum++;
    }
  }
  return size;
}

Tuple Marshaller::LoadTuple(std::shared_ptr<const Schema> schema, uint8_t* buffer) {
  uint32_t bitmask_nbytes = (schema->Size() + 7) / 8;
  std::vector<uint8_t> bitmask_bytes(bitmask_nbytes);
  std::memcpy(bitmask_bytes.data(), buffer, bitmask_nbytes);
  Bitmask is_null = Bitmask(bitmask_bytes);
  std::vector<Datum> values;
  buffer += bitmask_nbytes;
  for (size_t i = 0; i < schema->Size(); i++) {
    if (!is_null.Get(i)) {
      auto [value, size] = Load(buffer, schema->GetType(i));
      values.emplace_back(std::move(value));
      buffer += size;
    }
  }
  return Tuple{.values=values, .is_null=is_null};
}


}  // namespace db
