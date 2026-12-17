#include "db/execution/node.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <vector>

#include "db/access/indexed_table.h"
#include "db/common/macro.h"
#include "db/common/stream.h"
#include "db/execution/aggregation.h"
#include "db/execution/expression.h"
#include "db/plan/expression.h"
#include "db/plan/node.h"
#include "db/types/bitmask.h"

namespace db::exec {
namespace {

std::vector<size_t> ResolveColumns(const TableSource& source, const NamedSchema& requested_schema) {
  std::vector<size_t> columns;
  columns.reserve(requested_schema.Size());
  for (const Field& field : requested_schema.GetFields()) {
    size_t position = source.schema.IndexByName(field.name);
    if (source.schema.GetField(position).type != field.type) {
      throw std::runtime_error("scan column type does not match table schema");
    }
    columns.push_back(position);
  }
  return columns;
}

}  // namespace

class TableScanStream : public IStream<Tuple> {
 public:
  TableScanStream(std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> scan, std::vector<size_t> columns)
      : scan_(std::move(scan)), columns_(std::move(columns)) {}

  std::optional<Tuple> Next() override {
    std::optional<std::pair<TupleId, Tuple>> item = scan_->Next();
    if (!item) {
      return std::nullopt;
    }
    return ProjectTuple(item->second, columns_);
  }

 private:
  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> scan_;
  std::vector<size_t> columns_;
};

class ProjectionStream : public IStream<Tuple> {
 public:
  ProjectionStream(std::shared_ptr<IStream<Tuple>> child, std::vector<std::shared_ptr<expr::Expression>> expressions)
      : child_(child), expressions_(std::move(expressions)) {}

  std::optional<Tuple> Next() override {
    auto input = child_->Next();
    if (!input) {
      return std::nullopt;
    }
    Tuple result{.values = {}, .is_null = Bitmask(expressions_.size())};
    for (const auto& expression : expressions_) {
      auto value = expr::Evaluate(expression, *input);
      result.values.push_back(*value);
    }
    return result;
  }

 private:
  std::shared_ptr<IStream<Tuple>> child_;
  std::vector<std::shared_ptr<expr::Expression>> expressions_;
};

class FilterStream : public IStream<Tuple> {
 public:
  FilterStream(std::shared_ptr<IStream<Tuple>> child, std::shared_ptr<expr::Expression> filter)
      : child_(child), filter_(filter) {}

  std::optional<Tuple> Next() override {
    while (auto input = child_->Next()) {
      auto value = expr::Evaluate(filter_, *input);
      if (DatumLoadInt64(*value) != 0) {
        return input;
      }
    }
    return std::nullopt;
  }

 private:
  std::shared_ptr<IStream<Tuple>> child_;
  std::shared_ptr<expr::Expression> filter_;
};

class AggregationStream : public IStream<Tuple> {
 public:
  AggregationStream(std::shared_ptr<IStream<Tuple>> child, uint32_t group_by_count, std::vector<expr::AggregateFunction> functions)
      : child_(child), group_by_count_(group_by_count), functions_(functions) {
    Build();
  }

  std::optional<Tuple> Next() override {
    if (position_ == rows_.size()) {
      return std::nullopt;
    }
    return rows_[position_++];
  }

 private:
  using States = std::vector<std::unique_ptr<IAggregateState>>;

  States MakeStates() const {
    States states;
    for (auto function : functions_) {
      states.push_back(CreateAggregateState(function));
    }
    return states;
  }

  void Build() {
    std::map<std::vector<Datum>, States> groups;

    while (auto input = child_->Next()) {
      std::vector<Datum> key;
      for (uint32_t i = 0; i < group_by_count_; i++) {
        key.push_back(GetDatum(*input, i));
      }

      auto it = groups.find(key);
      if (it == groups.end()) {
        groups[key] = MakeStates();
        it = groups.find(key);
      }

      auto& states = it->second;
      for (uint64_t i = 0; i < states.size(); i++) {
        states[i]->Update(GetDatum(*input, group_by_count_ + i));
      }
    }

    for (const auto& [key, states] : groups) {
      Tuple result{.values = key, .is_null = Bitmask(group_by_count_ + functions_.size())};

      for (uint64_t i = 0; i < states.size(); i++) {
        auto value = states[i]->GetResult();
        if (value) {
          result.values.push_back(*value);
        } else {
          result.is_null.Set(group_by_count_ + i, true);
        }
      }

      rows_.push_back(result);
    }
  }

  std::shared_ptr<IStream<Tuple>> child_;
  uint32_t group_by_count_;
  std::vector<expr::AggregateFunction> functions_;
  std::vector<Tuple> rows_;
  size_t position_ = 0;
};

class SortStream : public IStream<Tuple> {
 public:
  SortStream(std::shared_ptr<IStream<Tuple>> child, std::vector<uint32_t> sort_keys, std::vector<bool> ascending) : rows_(Drain(child)) {
    std::sort(rows_.begin(), rows_.end(),
        [&](const auto& lhs, const auto& rhs) {
          for (uint64_t i = 0; i < sort_keys.size(); i++) {
            const auto& a = GetDatum(lhs, sort_keys[i]);
            const auto& b = GetDatum(rhs, sort_keys[i]);
            if (a != b) {
              if (ascending[i]) {
                return a < b;
              } else {
                return a > b;
              }
            }
          }
          return false;
        }
    );
  }

  std::optional<Tuple> Next() override {
    if (position_ == rows_.size()) {
      return std::nullopt;
    }
    return rows_[position_++];
  }

 private:
  std::vector<Tuple> rows_;
  size_t position_ = 0;
};

class CrossJoinStream : public IStream<Tuple> {
 public:
  CrossJoinStream(std::shared_ptr<IStream<Tuple>> lhs, std::shared_ptr<IStream<Tuple>> rhs)
      : left_(Drain(lhs)), right_(Drain(rhs)) {}

  std::optional<Tuple> Next() override {
    if (i_ == left_.size() || right_.empty()) {
      return std::nullopt;
    }
    Tuple result{.values = left_[i_].values, .is_null = Bitmask(left_[i_].values.size() + right_[j_].values.size())};
    result.values.insert(result.values.end(), right_[j_].values.begin(), right_[j_].values.end());
    j_++;
    if (j_ == right_.size()) {
      j_ = 0;
      i_++;
    }
    return result;
  }

 private:
  std::vector<Tuple> left_;
  std::vector<Tuple> right_;
  size_t i_ = 0;
  size_t j_ = 0;
};

class InnerJoinStream : public IStream<Tuple> {
 public:
  InnerJoinStream(std::shared_ptr<IStream<Tuple>> lhs, std::shared_ptr<IStream<Tuple>> rhs, std::shared_ptr<expr::Expression> lhs_expression, std::shared_ptr<expr::Expression> rhs_expression)
      : rhs_expression_(rhs_expression) {
    while (auto input = lhs->Next()) {
      auto key = expr::Evaluate(lhs_expression, *input);
      left_[*key].push_back(*input);
    }
    right_ = Drain(rhs);
  }

  std::optional<Tuple> Next() override {
    while (i_ < right_.size()) {
      auto key = expr::Evaluate(rhs_expression_, right_[i_]);
      auto it = left_.find(*key);
      if (it == left_.end()) {
        i_++;
        continue;
      }

      const auto& matches = it->second;
      Tuple result{.values = matches[j_].values, .is_null = Bitmask(matches[j_].values.size() + right_[i_].values.size())};
      result.values.insert(result.values.end(), right_[i_].values.begin(), right_[i_].values.end());

      j_++;
      if (j_ == matches.size()) {
        j_ = 0;
        i_++;
      }
      return result;
    }
    return std::nullopt;
  }

 private:
  std::map<Datum, std::vector<Tuple>> left_;
  std::vector<Tuple> right_;
  std::shared_ptr<expr::Expression> rhs_expression_;
  size_t i_ = 0;
  size_t j_ = 0;
};

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::InnerJoin> node, const IdToTable& id_to_table) {
  auto lhs = CreateStream(node->lhs, id_to_table);
  auto rhs = CreateStream(node->rhs, id_to_table);
  return std::make_shared<InnerJoinStream>(lhs, rhs, node->lhs_expression, node->rhs_expression);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::CrossJoin> node, const IdToTable& id_to_table) {
  auto lhs = CreateStream(node->lhs, id_to_table);
  auto rhs = CreateStream(node->rhs, id_to_table);
  return std::make_shared<CrossJoinStream>(lhs, rhs);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Aggregation> node,
                                                  const IdToTable& id_to_table) {
  auto child = CreateStream(node->child, id_to_table);
  return std::make_shared<AggregationStream>(child, node->group_by_field_count, node->aggregate_functions);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Projection> node,
                                                  const IdToTable& id_to_table) {
  auto child = CreateStream(node->child, id_to_table);
  return std::make_shared<ProjectionStream>(child, node->expressions);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Sort> node, const IdToTable& id_to_table) {
  auto child = CreateStream(node->child, id_to_table);
  return std::make_shared<SortStream>(child, node->sort_key_positions, node->is_ascending);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Filter> node, const IdToTable& id_to_table) {
  auto child = CreateStream(node->child, id_to_table);
  return std::make_shared<FilterStream>(child, node->filter);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::SequentialScan> node,
                                                  const IdToTable& id_to_table) {
  const TableSource& source = id_to_table.at(node->table_id);
  return std::make_shared<TableScanStream>(source.table->MakeScan(),
                                           ResolveColumns(source, *node->columns_to_retrieve));
}

std::shared_ptr<IStream<Tuple>> CreateStream(std::shared_ptr<plan::Node> node, const IdToTable& id_to_table) {
  switch (node->node_type) {
    case plan::NodeType::kInnerJoin:
      return CreateTypedStream(std::static_pointer_cast<plan::InnerJoin>(node), id_to_table);
    case plan::NodeType::kCrossJoin:
      return CreateTypedStream(std::static_pointer_cast<plan::CrossJoin>(node), id_to_table);
    case plan::NodeType::kAggregation:
      return CreateTypedStream(std::static_pointer_cast<plan::Aggregation>(node), id_to_table);
    case plan::NodeType::kProjection:
      return CreateTypedStream(std::static_pointer_cast<plan::Projection>(node), id_to_table);
    case plan::NodeType::kSort:
      return CreateTypedStream(std::static_pointer_cast<plan::Sort>(node), id_to_table);
    case plan::NodeType::kFilter:
      return CreateTypedStream(std::static_pointer_cast<plan::Filter>(node), id_to_table);
    case plan::NodeType::kSequentialScan:
      return CreateTypedStream(std::static_pointer_cast<plan::SequentialScan>(node), id_to_table);
    default:
      throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": unknown node type " +
                               std::to_string(static_cast<int>(node->node_type)));
  }
  throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": unknown node type " +
                           std::to_string(static_cast<int>(node->node_type)));
}

}  // namespace db::exec
