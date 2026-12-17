#include <gtest/gtest.h>

#include <algorithm>
#include <type_traits>

#include "db/access/lsm/compaction.h"
#include "db/storage/memory_file.h"
#include "tests/utils/lsm_utils.h"

namespace db::lsm {
namespace {

using Entry = std::pair<InternalKey, Value>;

CompactionInput MakeInput(const std::shared_ptr<ISSTableSerializer>& serializer, std::vector<Entry> entries,
                          size_t level = 0, size_t index = 0) {
  std::sort(entries.begin(), entries.end());
  auto file = std::make_shared<MemoryFile>();
  auto builder = serializer->NewFileBuilder(file);
  SSTableMetadata metadata;
  metadata.min_key = entries.front().first.user_key;
  metadata.max_key = entries.back().first.user_key;
  for (const auto& [key, value] : entries) {
    builder->Add(key, value);
    metadata.max_sequence_number = std::max(metadata.max_sequence_number, key.sequence_number);
  }
  builder->Finish();
  metadata.file_size = file->Size();
  return {level, index, file, metadata};
}

Entry PutVersion(uint8_t key, uint64_t sequence) {
  return {InternalKey{UserKey{key}, sequence, ValueType::kValue}, Value{static_cast<uint8_t>(sequence)}};
}

std::vector<Entry> ReadResult(const ISSTableSerializer& serializer, const CompactionResult& result) {
  std::vector<Entry> entries;
  for (const auto& output : result.outputs) {
    auto reader = serializer.FromFile(output.file);
    auto scan = reader->MakeScan();
    while (auto entry = scan->Next()) {
      entries.push_back(*entry);
    }
  }
  return entries;
}

TEST(Compaction, KeepsIntermediateVersionsAndAnchorBelowBoundary) {
  auto serializer = MakeSSTableFileFactory();
  CompactionPlan plan;
  plan.target_level = 1;
  plan.inputs.push_back(
      MakeInput(serializer, {PutVersion(1, 12), PutVersion(1, 9), PutVersion(1, 5), PutVersion(1, 2)}));
  Compactor compactor(serializer, 1024);
  auto result = compactor.Run(plan, GcContext{7});
  EXPECT_EQ(ReadResult(*serializer, result),
            (std::vector<Entry>{PutVersion(1, 12), PutVersion(1, 9), PutVersion(1, 5)}));
  EXPECT_EQ(ReadResult(*serializer, compactor.Run(plan, GcContext{12})), (std::vector<Entry>{PutVersion(1, 12)}));
}

TEST(Compaction, DropsOnlyUnneededBottommostTombstones) {
  auto serializer = MakeSSTableFileFactory();
  Entry deletion{InternalKey{UserKey{1}, 9, ValueType::kDeletion}, Value{}};
  CompactionPlan plan;
  plan.target_level = 1;
  plan.inputs.push_back(MakeInput(serializer, {deletion}, 0, 0));
  plan.inputs.push_back(MakeInput(serializer, {PutVersion(1, 5), PutVersion(1, 2)}, 0, 1));
  Compactor compactor(serializer, 1024);
  // Even at the bottom the deletion must remain while reads at 7 need version 5.
  plan.drop_tombstones = true;
  EXPECT_EQ(ReadResult(*serializer, compactor.Run(plan, GcContext{7})),
            (std::vector<Entry>{deletion, PutVersion(1, 5)}));
  EXPECT_TRUE(compactor.Run(plan, GcContext{9}).outputs.empty());
  // Outside the bottom, deleting the anchor tombstone could resurrect an older value.
  plan.drop_tombstones = false;
  EXPECT_EQ(ReadResult(*serializer, compactor.Run(plan, GcContext{9})), (std::vector<Entry>{deletion}));
}

TEST(Compaction, SplitsOutputWithoutSplittingAUserKey) {
  auto serializer = MakeSSTableFileFactory();
  std::vector<Entry> entries;
  for (uint64_t seq = 1; seq <= 10; ++seq) {
    entries.push_back(PutVersion(1, seq));
  }
  entries.push_back(PutVersion(2, 11));
  entries.push_back(PutVersion(3, 12));
  CompactionPlan plan;
  plan.inputs.push_back(MakeInput(serializer, entries));
  auto result = Compactor(serializer, 40).Run(plan, GcContext{0});
  ASSERT_EQ(result.outputs.size(), 2u);
  EXPECT_EQ(result.outputs[0].metadata.min_key, UserKey{1});
  EXPECT_EQ(result.outputs[0].metadata.max_key, UserKey{1});
  EXPECT_EQ(result.outputs[0].metadata.max_sequence_number, 10u);
  EXPECT_EQ(result.outputs[1].metadata.min_key, UserKey{2});
  EXPECT_EQ(result.outputs[1].metadata.max_key, UserKey{3});
  std::sort(entries.begin(), entries.end());
  EXPECT_EQ(ReadResult(*serializer, result), entries);
  for (const auto& output : result.outputs) {
    EXPECT_EQ(output.metadata.file_size, output.file->Size());
  }
}

TEST(Compaction, LevelPickerIncludesEntireDestinationAndPreservesInputs) {
  auto serializer = MakeSSTableFileFactory();
  auto levels = std::make_shared<TestVectorLevelsProvider>();
  for (auto [level, index, key] : {std::tuple{0u, 0u, 1u}, {0u, 1u, 2u}, {1u, 0u, 3u}, {2u, 0u, 2u}}) {
    auto input = MakeInput(serializer, {PutVersion(key, 1)}, level, index);
    levels->InsertTableFile(level, index, input.file, input.metadata);
  }
  auto picker = MakeLevelCompactionPicker(LsmOptions{});
  auto plan = picker->Pick(*levels);
  ASSERT_TRUE(plan);
  ASSERT_EQ(plan->inputs.size(), 3u);
  EXPECT_EQ(plan->target_level, 1u);
  EXPECT_FALSE(plan->drop_tombstones);  // L2 overlaps the output range.
  auto result = Compactor(serializer, 40).Run(*plan, GcContext{1});
  EXPECT_EQ(levels->NumTables(0), 2u);
  EXPECT_EQ(levels->NumTables(1), 1u);
  EXPECT_EQ(levels->PeekFile(0, 0), plan->inputs[0].file);
  EXPECT_EQ(ReadResult(*serializer, result),
            (std::vector<Entry>{PutVersion(1, 1), PutVersion(2, 1), PutVersion(3, 1)}));
}

TEST(LSMHistory, DuplicatePinsMoveAndReleaseTheirOwnBoundaries) {
  static_assert(!std::is_copy_constructible_v<HistoryPin>);
  static_assert(std::is_nothrow_move_constructible_v<HistoryPin>);
  static_assert(std::is_nothrow_move_assignable_v<HistoryPin>);
  auto serializer = MakeSSTableFileFactory();
  auto levels = std::make_shared<TestVectorLevelsProvider>();
  auto lsm = MakeLsm(LsmOptions{}, levels, serializer);
  UserKey key{1};
  lsm->Put(key, Value{1});
  lsm->Put(UserKey{2}, Value{2});
  std::optional<HistoryPin> first(lsm->PinHistory());
  std::optional<HistoryPin> duplicate(lsm->PinHistory());
  lsm->Put(key, Value{3});
  std::optional<HistoryPin> later(lsm->PinHistory());
  lsm->Put(key, Value{4});
  std::optional<HistoryPin> moved(std::move(*first));
  first.reset();
  auto compact = [&] {
    lsm->Put(UserKey{2}, Value{5});
    lsm->Flush();
    lsm->Put(UserKey{2}, Value{6});
    lsm->Flush();
  };
  auto stored_versions = [&] {
    std::vector<uint64_t> result;
    for (size_t level = 0; level < levels->NumLevels(); ++level) {
      for (size_t index = 0; index < levels->NumTables(level); ++index) {
        auto reader = serializer->FromFile(levels->PeekFile(level, index));
        auto scan = reader->MakeScan();
        while (auto entry = scan->Next()) {
          if (entry->first.user_key == key) {
            result.push_back(entry->first.sequence_number);
          }
        }
      }
    }
    std::sort(result.begin(), result.end());
    return result;
  };
  compact();
  EXPECT_EQ(stored_versions(), (std::vector<uint64_t>{1, 3, 4}));
  EXPECT_EQ(lsm->Get(key, 2), Value{1});  // Anchor strictly below the boundary.
  EXPECT_EQ(lsm->Get(key, 3), Value{3});  // Intermediate history protected by the oldest pin.
  moved.reset();
  compact();
  EXPECT_EQ(stored_versions(), (std::vector<uint64_t>{1, 3, 4}));  // Duplicate still owns H=2.
  // Move assignment releases the old registration at H=2 and takes ownership of H=3.
  *duplicate = std::move(*later);
  later.reset();
  compact();
  EXPECT_EQ(stored_versions(), (std::vector<uint64_t>{3, 4}));
  duplicate.reset();
  compact();
  EXPECT_EQ(stored_versions(), (std::vector<uint64_t>{4}));
  auto surviving_pin = lsm->PinHistory();
  lsm.reset();  // Destroying the pin afterwards must not dereference the dead LSM.
}

}  // namespace
}  // namespace db::lsm
