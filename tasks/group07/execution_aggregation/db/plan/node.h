#pragma once

#include <memory>
#include <optional>

#include "db/plan/expression.h"
#include "db/types/types.h"

namespace db::plan {

enum class NodeType {
  kInnerJoin,
  kCrossJoin,
  kAggregation,
  kProjection,
  kSort,
  kFilter,
  kSequentialScan,
  kScan = kSequentialScan,
};

struct Node {
  explicit Node(NodeType nt, std::shared_ptr<NamedSchema> output_schema = nullptr)
      : node_type(nt), output_schema_(std::move(output_schema)) {}

  const NodeType node_type;
  const std::shared_ptr<NamedSchema>& OutputSchema() const { return output_schema_; }

 protected:
  ~Node() = default;

 private:
  std::shared_ptr<NamedSchema> output_schema_;
};

struct InnerJoin : public Node {
  InnerJoin(std::shared_ptr<Node> l, std::shared_ptr<Node> r, std::shared_ptr<expr::Expression> l_expr,
            std::shared_ptr<expr::Expression> r_expr, std::shared_ptr<NamedSchema> output_schema = nullptr)
      : Node(NodeType::kInnerJoin, std::move(output_schema)),
        lhs(std::move(l)),
        rhs(std::move(r)),
        lhs_expression(std::move(l_expr)),
        rhs_expression(std::move(r_expr)) {}

  std::shared_ptr<Node> lhs;
  std::shared_ptr<Node> rhs;

  std::shared_ptr<expr::Expression> lhs_expression;
  std::shared_ptr<expr::Expression> rhs_expression;
};

struct CrossJoin : public Node {
  CrossJoin(std::shared_ptr<Node> l, std::shared_ptr<Node> r, std::shared_ptr<NamedSchema> output_schema = nullptr)
      : Node(NodeType::kCrossJoin, std::move(output_schema)), lhs(std::move(l)), rhs(std::move(r)) {}

  std::shared_ptr<Node> lhs;
  std::shared_ptr<Node> rhs;
};

struct Aggregation : public Node {
  Aggregation(std::shared_ptr<Node> c, uint32_t group_by_cnt, std::vector<expr::AggregateFunction> agg_funcs,
              std::shared_ptr<NamedSchema> output_schema = nullptr)
      : Node(NodeType::kAggregation, std::move(output_schema)),
        child(std::move(c)),
        group_by_field_count(group_by_cnt),
        aggregate_functions(std::move(agg_funcs)) {}

  std::shared_ptr<Node> child;
  uint32_t group_by_field_count;                             // Number of fields used for GROUP BY
  std::vector<expr::AggregateFunction> aggregate_functions;  // Aggregate function for each aggregate field
};

struct Projection : public Node {
  Projection(std::shared_ptr<Node> c, std::vector<std::shared_ptr<expr::Expression>> exprs,
             std::shared_ptr<NamedSchema> output_schema = nullptr)
      : Node(NodeType::kProjection, std::move(output_schema)), child(std::move(c)), expressions(std::move(exprs)) {}

  std::shared_ptr<Node> child;
  std::vector<std::shared_ptr<expr::Expression>> expressions;
};

struct Sort : public Node {
  Sort(std::shared_ptr<Node> c, std::vector<uint32_t> sort_keys, std::vector<bool> ascending)
      : Node(NodeType::kSort, c ? c->OutputSchema() : nullptr),
        child(std::move(c)),
        sort_key_positions(std::move(sort_keys)),
        is_ascending(std::move(ascending)) {}

  std::shared_ptr<Node> child;
  std::vector<uint32_t> sort_key_positions;  // Positions of fields to sort by
  std::vector<bool> is_ascending;            // true for ASC, false for DESC
};

struct Filter : public Node {
  Filter(std::shared_ptr<Node> c, std::shared_ptr<expr::Expression> f)
      : Node(NodeType::kFilter, c ? c->OutputSchema() : nullptr), child(std::move(c)), filter(std::move(f)) {}

  std::shared_ptr<Node> child;
  std::shared_ptr<expr::Expression> filter;
};

using TableId = db::TableId;

struct SequentialScan : public Node {
  SequentialScan(TableId t_id, std::shared_ptr<NamedSchema> columns)
      : Node(NodeType::kSequentialScan, columns), table_id(t_id), columns_to_retrieve(std::move(columns)) {}

  TableId table_id;
  std::shared_ptr<NamedSchema> columns_to_retrieve;
};

// Kept for compatibility with the earlier execution tasks.
using Scan = SequentialScan;

inline std::shared_ptr<NamedSchema> EvaluateSchema(std::shared_ptr<Node> node) {
  return node ? node->OutputSchema() : nullptr;
}

}  // namespace db::plan
