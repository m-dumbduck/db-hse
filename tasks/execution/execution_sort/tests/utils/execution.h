#pragma once

#include <stdexcept>
#include <tuple>

#include "db/access/indexed_table.h"
#include "db/access/table.h"
#include "db/execution/node.h"
#include "db/types/bitmask.h"
#include "db/types/types.h"

namespace db {

inline TupleId MockTupleId(size_t position) {
  TupleId result(sizeof(position));
  for (size_t i = 0; i < result.size(); ++i) {
    result[i] = static_cast<uint8_t>(position >> (8 * (result.size() - i - 1)));
  }
  return result;
}

inline size_t MockTuplePosition(const TupleId& id) {
  size_t result = 0;
  for (uint8_t byte : id) {
    result = (result << 8) | byte;
  }
  return result;
}

// Sequential in-memory source for executor tests; index operations are deliberately unsupported.
class MockTable : public IIndexedTable {
 public:
  explicit MockTable(std::vector<Tuple> tuples) {
    for (Tuple& tuple : tuples) {
      tuples_.push_back(std::move(tuple));
    }
  }

  TupleId AppendTuple(const Tuple& tuple) override {
    TupleId id = MockTupleId(tuples_.size());
    tuples_.push_back(tuple);
    return id;
  }

  void DeleteTuple(const TupleId& id) override {
    size_t position = MockTuplePosition(id);
    if (position < tuples_.size()) {
      tuples_[position] = std::nullopt;
    }
  }

  std::optional<Tuple> LoadTuple(const TupleId& id) const override {
    size_t position = MockTuplePosition(id);
    if (position >= tuples_.size()) {
      return std::nullopt;
    }
    return tuples_[position];
  }

  void Vacuum() override {}

  void VacuumFull() override {
    std::vector<std::optional<Tuple>> compacted;
    for (auto& tuple : tuples_) {
      if (tuple) {
        compacted.push_back(std::move(tuple));
      }
    }
    tuples_ = std::move(compacted);
  }

  class MockStream : public IStream<std::pair<TupleId, Tuple>> {
   public:
    explicit MockStream(const std::vector<std::optional<Tuple>>& tuples) : tuples_(tuples) {}

    std::optional<std::pair<TupleId, Tuple>> Next() override {
      while (position_ < tuples_.size()) {
        size_t current = position_++;
        if (tuples_[current]) {
          return std::make_pair(MockTupleId(current), *tuples_[current]);
        }
      }
      return std::nullopt;
    }

   private:
    std::vector<std::optional<Tuple>> tuples_;
    size_t position_ = 0;
  };

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeScan() const override {
    return std::make_shared<MockStream>(tuples_);
  }

  void AddIndex(const std::string&, std::vector<size_t>, std::shared_ptr<IBTree>,
                std::shared_ptr<TupleComparator>) override {
    throw std::logic_error("MockTable does not support indexes");
  }

  void RemoveIndex(const std::string&) override { throw std::logic_error("MockTable does not support indexes"); }

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexForwardScan(const std::string&, std::optional<Tuple>,
                                                                           std::optional<Tuple>) const override {
    throw std::logic_error("MockTable does not support indexes");
  }

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexBackwardScan(const std::string&, std::optional<Tuple>,
                                                                            std::optional<Tuple>) const override {
    throw std::logic_error("MockTable does not support indexes");
  }

 private:
  std::vector<std::optional<Tuple>> tuples_;
};

inline exec::TableSource MakeTableSource(const std::shared_ptr<NamedSchema>& schema, std::vector<Tuple> tuples) {
  return exec::TableSource{.schema = *schema, .table = std::make_shared<MockTable>(std::move(tuples))};
}

struct NaiveTupleComparator {
  bool operator()(const Tuple& lhs, const Tuple& rhs) const {
    return std::tie(lhs.values, lhs.is_null.Bytes()) < std::tie(rhs.values, rhs.is_null.Bytes());
  }
};

}  // namespace db
