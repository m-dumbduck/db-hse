#pragma once

#include <memory>
#include <optional>

#include "db/wal/types.h"

namespace db {

enum class CacheLookupStatus {
  kMiss,
  kValue,
  kDeleted,
};

struct CacheLookup {
  CacheLookupStatus status;
  std::optional<Value> value;
};

class IPersistentStorage {
 public:
  virtual std::optional<Value> Get(const Key& key) const = 0;
  virtual void Put(const Key& key, const Value& value) = 0;
  virtual void Delete(const Key& key) = 0;

  virtual ~IPersistentStorage() = default;
};

class IDatabaseCache {
 public:
  virtual CacheLookup Lookup(const Key& key) const = 0;

  // Returns true on success, or false if the cache is full.
  virtual bool Put(const Key& key, const Value& value) = 0;

  // Returns true on success, or false if the cache is full.
  virtual bool Delete(const Key& key) = 0;

  virtual void Flush(const std::shared_ptr<IPersistentStorage>& storage) = 0;

  virtual ~IDatabaseCache() = default;
};

}  // namespace db
