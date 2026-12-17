#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

#include "db/wal/storage.h"

namespace db::test {

struct PersistentStorageOptions {
  std::optional<size_t> stop_before_write;
};

std::shared_ptr<IPersistentStorage> MakePersistentStorage(const std::string& data_file,
                                                          PersistentStorageOptions options = {});

std::shared_ptr<IDatabaseCache> MakeDatabaseCache(size_t capacity);

}  // namespace db::test
