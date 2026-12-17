#pragma once

#include <cstdint>
#include <memory>
#include <optional>

#include "db/storage/frame.h"
#include "db/types/tuple.h"
#include "db/types/types.h"

namespace db {

using TupleLocalId = uint16_t;

class ITablePage {
 public:
  virtual TupleLocalId AppendTuple(const Tuple&) = 0;
  virtual void DeleteTuple(TupleLocalId) = 0;
  virtual std::optional<Tuple> LoadTuple(TupleLocalId) = 0;
  virtual void ReplaceTuple(TupleLocalId, const Tuple&) = 0;
  virtual TupleLocalId TupleCount() = 0;
  virtual uint16_t FreeSpace() = 0;
  virtual void Vacuum() = 0;

  virtual ~ITablePage() = default;
};

std::shared_ptr<ITablePage> MakeTablePage(std::shared_ptr<IFrame>, std::shared_ptr<const Schema> schema);

}  // namespace db
