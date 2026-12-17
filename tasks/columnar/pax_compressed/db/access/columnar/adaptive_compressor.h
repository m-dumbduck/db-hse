#pragma once

#include <memory>

#include "db/access/columnar/compressor.h"

namespace db {

std::shared_ptr<ICompressor> MakeAdaptiveCompressor();

}  // namespace db
