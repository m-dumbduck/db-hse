#include "db/recovery/shadow_paging.h"

#include <map>
#include <stdexcept>
#include <utility>

#include "db/common/macro.h"

namespace db {
namespace {}  // namespace

std::shared_ptr<IShadowPaging> MakeShadowPaging(std::shared_ptr<IShadowStorage> storage) { THROW_NOT_IMPLEMENTED; }

}  // namespace db
