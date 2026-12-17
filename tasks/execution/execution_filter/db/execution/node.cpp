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

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::InnerJoin> node, const IdToTable& id_to_table) {
  THROW_NOT_IMPLEMENTED;
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::CrossJoin> node, const IdToTable& id_to_table) {
  THROW_NOT_IMPLEMENTED;
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Aggregation> node,
                                                  const IdToTable& id_to_table) {
  THROW_NOT_IMPLEMENTED;
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Projection> node,
                                                  const IdToTable& id_to_table) {
  auto child = CreateStream(node->child, id_to_table);
  return std::make_shared<ProjectionStream>(child, node->expressions);
}

std::shared_ptr<IStream<Tuple>> CreateTypedStream(std::shared_ptr<plan::Sort> node, const IdToTable& id_to_table) {
  THROW_NOT_IMPLEMENTED;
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
