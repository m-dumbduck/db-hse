#pragma once

#include <cstring>
#include <memory>
#include <vector>

#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db {

class Marshaller {
 public:
  static uint32_t RequiredSpace(const Datum& value, TypeId type);
  static uint32_t Store(const Datum& value, uint8_t* buf, TypeId type);
  static std::pair<Datum, uint32_t> Load(const uint8_t* buf, TypeId type);

  static uint32_t RequiredSpaceTuple(const std::vector<Datum>& values, const Bitmask& is_null,
                                     std::shared_ptr<const Schema> schema);
  static uint32_t StoreTuple(const std::vector<Datum>& values, const Bitmask& is_null,
                             std::shared_ptr<const Schema> schema, uint8_t* buffer);
  static Tuple LoadTuple(std::shared_ptr<const Schema> schema, uint8_t* buffer);
};

}  // namespace db
