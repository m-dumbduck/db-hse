#include "db/access/lsm/bloom_filter.h"

#include <stdexcept>

#include "db/common/macro.h"

namespace db::lsm {

std::unique_ptr<IFilterBuilder> MakeFilterBuilder(size_t bit_count, size_t hash_count) { THROW_NOT_IMPLEMENTED; }

std::unique_ptr<IFilterDeserializer> MakeFilterDeserializer() { THROW_NOT_IMPLEMENTED; }

}  // namespace db::lsm
