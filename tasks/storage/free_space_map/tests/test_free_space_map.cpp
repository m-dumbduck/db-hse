#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>
#include <random>

#include "db/access/heap/free_space_map.h"
#include "db/storage/file.h"
#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"
#include "db/storage/memory_file.h"
#include "gtest/gtest.h"

namespace db {

class FsmCountingFrameProvider : public IFrameProvider {
 public:
  explicit FsmCountingFrameProvider(std::shared_ptr<IFrameProvider> provider) : provider_(provider) {}

  std::shared_ptr<IFrame> GetFrame(FrameId id) override {
    ++count_;
    return provider_->GetFrame(id);
  }

  uint64_t QueryCount() { return count_; }

  void ResetQueryCount() { count_ = 0; }

 private:
  uint64_t count_ = 0;
  std::shared_ptr<IFrameProvider> provider_;
};

class FrameMaker : public IFsmFrameManager {
 public:
  explicit FrameMaker(std::shared_ptr<SlicedFile> file, std::shared_ptr<IFrameProvider> frame_provider,
                      uint16_t table_id)
      : file_(file), frame_provider_(frame_provider), table_id_(table_id) {}

  uint64_t AppendFrame() override {
    file_->AppendPage();
    return file_->PageCount() - 1;
  }

  void DeleteLastFrame() override {
    ++deleted_frames_;
    file_->Truncate(file_->PageCount() - 1);
  }

  uint64_t FrameCount() const override { return file_->PageCount(); }

  uint64_t DeletedFrameCount() const { return deleted_frames_; }

  std::shared_ptr<IFrame> GetFrame(uint64_t page_id) override {
    return frame_provider_->GetFrame(FrameId{.table_id = table_id_, .page_id = page_id});
  }

 private:
  std::shared_ptr<SlicedFile> file_;
  std::shared_ptr<IFrameProvider> frame_provider_;
  uint16_t table_id_;
  uint64_t deleted_frames_ = 0;
};

constexpr uint32_t kPageSize = 4096;

TEST(FreeSpaceMap, BasicInitialization) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kPageSize, 1);
  ASSERT_NE(free_space_map, nullptr);
}

TEST(FreeSpaceMap, FindPageWithFreeSpaceEmpty) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kPageSize, 1);

  auto result = free_space_map->FindPageWithFreeSpace(100);
  ASSERT_FALSE(result.has_value());
}

TEST(FreeSpaceMap, UpdateAndFindPage) {
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kPageSize, 1);

  constexpr uint32_t kTotalPages = 10;
  constexpr uint32_t kPageWithFreeSpace = 5;

  for (uint16_t i = 0; i < kTotalPages; ++i) {
    free_space_map->AppendPage();
    free_space_map->UpdatePageFreeSpace(i, 100);
  }

  auto not_found_result = free_space_map->FindPageWithFreeSpace(500);
  ASSERT_FALSE(not_found_result.has_value());

  free_space_map->UpdatePageFreeSpace(kPageWithFreeSpace, 1000);

  auto found_result = free_space_map->FindPageWithFreeSpace(500);
  ASSERT_TRUE(found_result.has_value());
  ASSERT_EQ(*found_result, kPageWithFreeSpace);
}

TEST(FreeSpaceMap, MultiplePagesOneLayer) {
  constexpr uint32_t kSmallPageSize = 4096;
  constexpr uint32_t kError = kSmallPageSize / std::numeric_limits<uint8_t>::max() - 1;
  constexpr uint32_t kPages = 50;

  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto counting_frame_provider = std::make_shared<FsmCountingFrameProvider>(frame_provider);

  auto frame_maker = std::make_shared<FrameMaker>(slicer, counting_frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 1);

  std::mt19937_64 rnd(2101);

  std::vector<uint32_t> remaining_sizes(kPages);
  for (uint32_t i = 0; i < kPages; ++i) {
    free_space_map->AppendPage();

    remaining_sizes[i] = rnd() % kSmallPageSize;
    free_space_map->UpdatePageFreeSpace(i, remaining_sizes[i]);
  }

  uint32_t max_empty_space = kSmallPageSize - kSmallPageSize / 256 - 1;
  uint64_t remaining_space = std::accumulate(remaining_sizes.begin(), remaining_sizes.end(), 0);

  while (max_empty_space > 0) {
    counting_frame_provider->ResetQueryCount();
    bool recreate_fsm = rnd() % 10 == 0;
    if (recreate_fsm) {
      free_space_map.reset();  // get rid of all SavingFrame references, so that data in memory file
                               // is up to date
      free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 1);
    }

    uint32_t query = rnd() % max_empty_space + 1;
    auto candidate = free_space_map->FindPageWithFreeSpace(query);
    ASSERT_LE(counting_frame_provider->QueryCount(), recreate_fsm ? 2 : 1);
    if (candidate == std::nullopt) {
      max_empty_space = query - 1;

      for (uint32_t i = 0; i < kPages; ++i) {
        ASSERT_LT(remaining_sizes[i], query + kError);
      }

    } else {
      ASSERT_LE(query, remaining_sizes[*candidate]);
      remaining_space -= query;

      remaining_sizes[*candidate] -= query;
      free_space_map->UpdatePageFreeSpace(*candidate, remaining_sizes[*candidate]);
    }
  }

  ASSERT_LE(remaining_space, kError * kPages);

  uint64_t file_size = memory_file->Size();
  ASSERT_LT(file_size, kPages * 2 + kSmallPageSize);
}

TEST(FreeSpaceMap, MultiplePagesTwoLayers) {
  constexpr uint32_t kPageSize = 4096;
  constexpr uint32_t kError = kPageSize / std::numeric_limits<uint8_t>::max() - 1;
  constexpr uint32_t kPages = 10000;

  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto counting_frame_provider = std::make_shared<FsmCountingFrameProvider>(frame_provider);

  auto frame_maker = std::make_shared<FrameMaker>(slicer, counting_frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kPageSize, 2);

  std::mt19937_64 rnd(2101);

  std::vector<uint32_t> remaining_sizes(kPages);
  for (uint32_t i = 0; i < kPages; ++i) {
    free_space_map->AppendPage();

    remaining_sizes[i] = rnd() % kPageSize;
    free_space_map->UpdatePageFreeSpace(i, remaining_sizes[i]);
  }

  uint32_t max_empty_space = kPageSize - kPageSize / 256 - 1;

  uint64_t remaining_space = std::accumulate(remaining_sizes.begin(), remaining_sizes.end(), 0);

  while (max_empty_space > 0) {
    counting_frame_provider->ResetQueryCount();
    bool recreate_fsm = rnd() % 100 == 0;
    if (recreate_fsm) {
      free_space_map.reset();  // get rid of all SavingFrame references, so that data in memory file
                               // is up to date
      free_space_map = MakeFreeSpaceMap(frame_maker, kPageSize, 2);
    }

    uint32_t query = rnd() % max_empty_space + 1;
    auto candidate = free_space_map->FindPageWithFreeSpace(query);
    ASSERT_LE(counting_frame_provider->QueryCount(), recreate_fsm ? 3 : 2);
    if (candidate == std::nullopt) {
      max_empty_space = query - 1;

      for (uint32_t i = 0; i < kPages; ++i) {
        ASSERT_LT(remaining_sizes[i], query + kError);
      }

    } else {
      ASSERT_LE(query, remaining_sizes[*candidate]);
      remaining_space -= query;

      remaining_sizes[*candidate] -= query;
      free_space_map->UpdatePageFreeSpace(*candidate, remaining_sizes[*candidate]);
    }
  }

  ASSERT_LE(remaining_space, kError * kPages);
  uint64_t file_size = memory_file->Size();
  ASSERT_LT(file_size, (2 * kPages + kPageSize) + kPageSize);
}

TEST(FreeSpaceMap, MultiplePagesThreeLayers) {
  constexpr uint32_t kSmallPageSize = 256;
  constexpr uint32_t kError = kSmallPageSize / std::numeric_limits<uint8_t>::max() - 1;
  constexpr uint32_t kPages = 128 * 128;

  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 3);

  std::mt19937_64 rnd(2101);

  std::vector<uint32_t> remaining_sizes(kPages);
  for (uint32_t i = 0; i < kPages; ++i) {
    free_space_map->AppendPage();

    remaining_sizes[i] = rnd() % kSmallPageSize;
    free_space_map->UpdatePageFreeSpace(i, remaining_sizes[i]);
  }

  uint32_t max_empty_space = kSmallPageSize - kSmallPageSize / 256 - 1;

  uint64_t remaining_space = std::accumulate(remaining_sizes.begin(), remaining_sizes.end(), 0);

  while (max_empty_space > 0) {
    uint32_t query = rnd() % max_empty_space + 1;
    auto candidate = free_space_map->FindPageWithFreeSpace(query);
    if (candidate == std::nullopt) {
      max_empty_space = query - 1;

      for (uint32_t i = 0; i < kPages; ++i) {
        ASSERT_LT(remaining_sizes[i], query + kError);
      }

    } else {
      ASSERT_LE(query, remaining_sizes[*candidate]);
      remaining_space -= query;

      remaining_sizes[*candidate] -= query;
      free_space_map->UpdatePageFreeSpace(*candidate, remaining_sizes[*candidate]);
    }
  }

  ASSERT_LE(remaining_space, kError * kPages);

  uint64_t file_size = memory_file->Size();
  ASSERT_LT(file_size, (kPages * 2 + kSmallPageSize) + (kSmallPageSize / 2) * kSmallPageSize + kSmallPageSize);
}

TEST(FreeSpaceMap, RemovePageBasic) {
  constexpr uint32_t kSmallPageSize = 256;
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 1);

  constexpr uint32_t kTotalPages = 5;
  for (uint32_t i = 0; i < kTotalPages; ++i) {
    free_space_map->AppendPage();
    free_space_map->UpdatePageFreeSpace(i, 100 + i * 10);
  }

  auto result = free_space_map->FindPageWithFreeSpace(135);
  ASSERT_TRUE(result.has_value());

  free_space_map->RemovePage();

  auto result_after_remove = free_space_map->FindPageWithFreeSpace(140);
  ASSERT_FALSE(result_after_remove.has_value());

  auto result_after_remove_2 = free_space_map->FindPageWithFreeSpace(130);
  ASSERT_TRUE(result_after_remove_2.has_value());
}

TEST(FreeSpaceMap, RemovePageAll) {
  constexpr uint32_t kSmallPageSize = 256;
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 1);

  constexpr uint32_t kTotalPages = 3;
  for (uint32_t i = 0; i < kTotalPages; ++i) {
    free_space_map->AppendPage();
    free_space_map->UpdatePageFreeSpace(i, 100 + i * 10);
  }

  for (uint32_t i = 0; i < kTotalPages; ++i) {
    free_space_map->RemovePage();
  }

  auto result = free_space_map->FindPageWithFreeSpace(100);
  ASSERT_FALSE(result.has_value());
}

TEST(FreeSpaceMap, RemovePageTwoLayers) {
  constexpr uint32_t kSmallPageSize = 256;
  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 2);

  constexpr uint32_t kTotalPages = 300;
  for (uint32_t i = 0; i < kTotalPages; ++i) {
    free_space_map->AppendPage();
    free_space_map->UpdatePageFreeSpace(i, i / 20);
  }

  ASSERT_TRUE(free_space_map->FindPageWithFreeSpace(14).has_value());
  ASSERT_FALSE(free_space_map->FindPageWithFreeSpace(17).has_value());

  constexpr uint32_t kPagesToRemove = 50;
  for (uint32_t i = 0; i < kPagesToRemove; ++i) {
    free_space_map->RemovePage();
  }

  ASSERT_TRUE(free_space_map->FindPageWithFreeSpace(10).has_value());
  ASSERT_FALSE(free_space_map->FindPageWithFreeSpace(14).has_value());

  for (uint32_t i = 0; i < kTotalPages - kPagesToRemove; ++i) {
    free_space_map->RemovePage();
  }

  ASSERT_FALSE(free_space_map->FindPageWithFreeSpace(1).has_value());
}

TEST(FreeSpaceMap, AppendAndRemoveAfterReopen) {
  constexpr uint32_t kSmallPageSize = 256;
  constexpr uint32_t kExistingPages = 3;

  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 2);
  for (uint32_t page = 0; page < kExistingPages; ++page) {
    free_space_map->AppendPage();
    free_space_map->UpdatePageFreeSpace(page, 100);
  }

  free_space_map.reset();
  free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 2);

  free_space_map->AppendPage();
  free_space_map->UpdatePageFreeSpace(kExistingPages, 240);
  ASSERT_EQ(free_space_map->FindPageWithFreeSpace(200), kExistingPages);

  free_space_map->RemovePage();
  ASSERT_FALSE(free_space_map->FindPageWithFreeSpace(200).has_value());
  ASSERT_TRUE(free_space_map->FindPageWithFreeSpace(100).has_value());
}

TEST(FreeSpaceMap, RemovePageReleasesUnusedFrames) {
  constexpr uint32_t kSmallPageSize = 256;
  constexpr uint32_t kPagesToRemove = 1;

  auto memory_file = std::make_shared<MemoryFile>();
  auto slicer = std::make_shared<SlicedFile>(kSmallPageSize, memory_file);

  auto frame_provider = std::make_shared<FileFrameProvider>(slicer);
  auto frame_maker = std::make_shared<FrameMaker>(slicer, frame_provider, 1);

  auto free_space_map = MakeFreeSpaceMap(frame_maker, kSmallPageSize, 2);
  free_space_map->AppendPage();

  const uint64_t initial_frame_count = frame_maker->FrameCount();
  for (uint32_t page = 1; page <= kSmallPageSize && frame_maker->FrameCount() == initial_frame_count; ++page) {
    free_space_map->AppendPage();
  }
  ASSERT_GT(frame_maker->FrameCount(), initial_frame_count);

  for (uint32_t page = 0; page < kPagesToRemove; ++page) {
    free_space_map->RemovePage();
  }

  ASSERT_EQ(frame_maker->DeletedFrameCount(), kPagesToRemove);
  ASSERT_EQ(frame_maker->FrameCount(), initial_frame_count) << "deleted frame was written back";
}

}  // namespace db
