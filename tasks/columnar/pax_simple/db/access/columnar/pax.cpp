#include "db/access/columnar/pax.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/access/columnar/compressor.h"
#include "db/common/macro.h"

namespace db {

std::shared_ptr<IPaxFileWriter> MakePaxFileWriter(std::shared_ptr<IFile> file,
                                                  std::shared_ptr<const ICompressor> compressor) {
  THROW_NOT_IMPLEMENTED;
}

std::shared_ptr<IPaxFileReader> MakePaxFileReader(std::shared_ptr<const IFile> file,
                                                  std::shared_ptr<const ICompressor> compressor) {
  THROW_NOT_IMPLEMENTED;
}

}  // namespace db
