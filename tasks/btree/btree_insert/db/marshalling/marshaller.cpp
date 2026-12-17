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
namespace {}  // namespace

uint32_t Marshaller::RequiredSpace(const Datum& value, TypeId type) { THROW_NOT_IMPLEMENTED; }

uint32_t Marshaller::Store(const Datum& value, uint8_t* buf, TypeId type) { THROW_NOT_IMPLEMENTED; }

std::pair<Datum, uint32_t> Marshaller::Load(const uint8_t* buf, TypeId type) { THROW_NOT_IMPLEMENTED; }

uint32_t Marshaller::RequiredSpaceTuple(const std::vector<Datum>& values, const Bitmask& is_null,
                                        std::shared_ptr<const Schema> schema) {
  THROW_NOT_IMPLEMENTED;
}

uint32_t Marshaller::StoreTuple(const std::vector<Datum>& values, const Bitmask& is_null,
                                std::shared_ptr<const Schema> schema, uint8_t* buffer) {
  THROW_NOT_IMPLEMENTED;
}

Tuple Marshaller::LoadTuple(std::shared_ptr<const Schema> schema, uint8_t* buffer) { THROW_NOT_IMPLEMENTED; }

}  // namespace db
