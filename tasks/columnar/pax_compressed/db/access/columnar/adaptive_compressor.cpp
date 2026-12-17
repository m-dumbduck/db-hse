#include "db/access/columnar/adaptive_compressor.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/access/columnar/encoding.h"
#include "db/common/macro.h"

namespace db {

std::shared_ptr<ICompressor> MakeAdaptiveCompressor() { THROW_NOT_IMPLEMENTED; }

}  // namespace db
