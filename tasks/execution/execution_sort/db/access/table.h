#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "db/common/stream.h"
#include "db/types/tuple.h"

namespace db {

using TupleId = std::vector<uint8_t>;

inline std::string TupleIdToString(const TupleId& id) {
  std::string result(id.size(), '\0');
  if (!id.empty()) {
    std::memcpy(result.data(), id.data(), id.size());
  }
  return result;
}

inline TupleId TupleIdFromString(const std::string& encoded) {
  TupleId result(encoded.size());
  if (!encoded.empty()) {
    std::memcpy(result.data(), encoded.data(), encoded.size());
  }
  return result;
}

class ITable {
 public:
  virtual TupleId AppendTuple(const Tuple& tuple) = 0;
  virtual void DeleteTuple(const TupleId&) = 0;
  virtual TupleId UpdateTuple(const TupleId& id, const Tuple& tuple) {
    if (!LoadTuple(id)) {
      return id;
    }
    TupleId new_id = AppendTuple(tuple);
    DeleteTuple(id);
    return new_id;
  }
  virtual std::optional<Tuple> LoadTuple(const TupleId&) const = 0;
  virtual void Vacuum() = 0;
  virtual void VacuumFull() = 0;
  virtual std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeScan() const = 0;

  virtual ~ITable() = default;
};

}  // namespace db
