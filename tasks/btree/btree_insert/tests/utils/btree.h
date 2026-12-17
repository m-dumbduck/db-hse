#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "db/access/btree/btree.h"
#include "db/access/btree/frame_manager.h"
#include "db/common/comparator.h"
#include "db/storage/memory_frame.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"
#include "db/types/tuple.h"
#include "db/types/types.h"
#include "tests/utils/tuple.h"

namespace db {

struct SmallTree {
  std::shared_ptr<BTreeMemoryFrameProvider> frame_provider;
  std::shared_ptr<const Schema> schema;
  std::shared_ptr<TupleComparator> comparator;
  std::shared_ptr<IBTree> btree;
  // tuples[i] is the i-th inserted (key, "str<key>") row, key_tuples[i] its key column only.
  std::vector<Tuple> tuples;
  std::vector<Tuple> key_tuples;
};

// An empty tree over (int64 key, string value) rows, keyed by the first column.
inline SmallTree MakeEmptySmallTree() {
  SmallTree tree;
  tree.frame_provider = std::make_shared<BTreeMemoryFrameProvider>(4096);
  tree.schema = std::make_shared<const Schema>(std::vector<TypeId>{type_id::kInt64, type_id::kString});
  tree.comparator = std::make_shared<TupleComparator>(
      std::vector<std::shared_ptr<IDatumComparator>>{std::make_shared<Int64Comparator>()});
  tree.btree = MakeBTree(tree.frame_provider, tree.schema, tree.comparator);
  return tree;
}

// The same tree with keys 0..9 inserted in the order 5, 2, 8, 1, 9, 3, 7, 0, 4, 6.
inline SmallTree MakeSmallTree() {
  SmallTree tree = MakeEmptySmallTree();
  for (int64_t value : {5, 2, 8, 1, 9, 3, 7, 0, 4, 6}) {
    Tuple tuple{.values = {DatumStoreInt64(value), DatumStoreString("str" + std::to_string(value))},
                .is_null = Bitmask(2)};
    tree.tuples.push_back(tuple);
    tree.key_tuples.push_back(ExtractKeyColumns(tuple, 1));
    tree.btree->Insert(tuple);
  }
  return tree;
}

class CountingFrameProvider : public IBTreeFrameManager {
 public:
  explicit CountingFrameProvider(std::shared_ptr<IBTreeFrameManager> provider) : provider_(provider) {}

  std::shared_ptr<IFrame> GetFrame(uint64_t id) override {
    ++count_;
    return provider_->GetFrame(id);
  }

  uint64_t CreateFrame() override { return provider_->CreateFrame(); }

  void DeleteFrame(uint64_t id) override { provider_->DeleteFrame(id); }

  uint64_t QueryCount() { return count_; }

 private:
  uint64_t count_ = 0;
  std::shared_ptr<IBTreeFrameManager> provider_;
};

}  // namespace db
