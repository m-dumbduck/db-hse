#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

#include "db/storage/buffer_pool.h"
#include "db/storage/frame.h"
#include "db/storage/memory_file.h"
#include "db/storage/memory_frame.h"
#include "gtest/gtest.h"

namespace db {

namespace {

inline uint16_t GetNumberFromData(uint8_t* data) {
  uint16_t result;
  std::memcpy(&result, data, sizeof(uint16_t));
  return result;
}

class FrameProvider : public IFrameProvider {
 public:
  struct Slot {
    uint32_t created = 0;
    uint32_t deleted = 0;
    std::shared_ptr<IFrame> frame;
  };

  FrameProvider(uint16_t total_entries) {
    pool_.reserve(total_entries);
    for (uint16_t i = 0; i < total_entries; ++i) {
      std::vector<uint8_t> data(2, '0');
      std::memcpy(data.data(), &i, sizeof(uint16_t));
      Slot slot;
      slot.frame = std::make_shared<MemoryFrame>(data);
      pool_.push_back(slot);
    }
  }

  class CountingFrame : public IFrame {
   public:
    CountingFrame(std::shared_ptr<IFrame> frame, uint32_t& updated_on_delete)
        : frame_(frame), updated_on_delete_(updated_on_delete) {}

    uint8_t* Data() override { return frame_->Data(); }
    uint64_t Size() override { return frame_->Size(); }

    void MarkDirty() override { frame_->MarkDirty(); }

    ~CountingFrame() { ++updated_on_delete_; }

   private:
    std::shared_ptr<IFrame> frame_;
    uint32_t& updated_on_delete_;
  };

  std::shared_ptr<IFrame> GetFrame(FrameId id) override {
    auto& slot = pool_.at(id.page_id);
    ++slot.created;
    return std::make_shared<CountingFrame>(slot.frame, slot.deleted);
  }

  std::vector<Slot> pool_;
};

TEST(BufferPool, SanityCheck) {
  constexpr uint16_t kTotalFrames = 16;
  constexpr uint16_t kBufferPoolSize = 4;

  auto frame_pool = std::make_shared<FrameProvider>(kTotalFrames);
  std::shared_ptr<IBufferPool> buffer_pool = MakeBufferPool(frame_pool, kBufferPoolSize);

  for (uint16_t iter = 0; iter < 3; ++iter) {
    for (uint16_t i = 0; i < kTotalFrames; ++i) {
      auto frame = buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = i});
      EXPECT_EQ(GetNumberFromData(frame->Data()), i);
    }
  }
}

TEST(BufferPool, FitsInBufferCompletely) {
  constexpr uint16_t kTotalFrames = 16;
  constexpr uint16_t kBufferPoolSize = 20;

  auto frame_pool = std::make_shared<FrameProvider>(kTotalFrames);
  std::shared_ptr<IBufferPool> buffer_pool = MakeBufferPool(frame_pool, kBufferPoolSize);

  for (uint16_t iter = 0; iter < 3; ++iter) {
    for (uint16_t i = 0; i < kTotalFrames; ++i) {
      auto frame = buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = i});
      EXPECT_EQ(GetNumberFromData(frame->Data()), i);
    }
  }

  for (uint16_t i = 0; i < kTotalFrames; ++i) {
    ASSERT_EQ(frame_pool->pool_[i].created, 1);
    ASSERT_EQ(frame_pool->pool_[i].deleted, 0);
  }

  buffer_pool.reset();

  for (uint16_t i = 0; i < kTotalFrames; ++i) {
    ASSERT_EQ(frame_pool->pool_[i].created, 1);
    ASSERT_EQ(frame_pool->pool_[i].deleted, 1);
  }
}

TEST(BufferPool, DoesNotFit) {
  constexpr uint16_t kTotalFrames = 8;
  constexpr uint16_t kBufferPoolSize = 4;

  auto frame_pool = std::make_shared<FrameProvider>(kTotalFrames);
  std::shared_ptr<IBufferPool> buffer_pool = MakeBufferPool(frame_pool, kBufferPoolSize);

  for (uint16_t i = 0; i < kBufferPoolSize; ++i) {
    auto frame = buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = i});
    EXPECT_EQ(GetNumberFromData(frame->Data()), i);
  }

  auto frame = buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = kBufferPoolSize});
  uint16_t evicted = 0;

  for (uint16_t i = 0; i < kBufferPoolSize; ++i) {
    ASSERT_EQ(frame_pool->pool_[i].created, 1);
    ASSERT_LE(frame_pool->pool_[i].deleted, 1);

    evicted += frame_pool->pool_[i].deleted;
  }

  EXPECT_EQ(evicted, 1);
}

TEST(BufferPool, MustEvictNonPinned) {
  constexpr uint16_t kTotalFrames = 13;
  constexpr uint16_t kBufferPoolSize = 7;
  constexpr uint16_t kPageToEvict = 4;

  auto frame_pool = std::make_shared<FrameProvider>(kTotalFrames);
  std::shared_ptr<IBufferPool> buffer_pool = MakeBufferPool(frame_pool, kBufferPoolSize);

  std::vector<std::shared_ptr<IFrame>> acquired_frames;
  for (uint16_t i = 0; i < kBufferPoolSize; ++i) {
    acquired_frames.emplace_back(buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = i}));
  }

  for (uint16_t i = 0; i < kBufferPoolSize; ++i) {
    ASSERT_EQ(frame_pool->pool_[i].created, 1);
    ASSERT_EQ(frame_pool->pool_[i].deleted, 0);
  }

  acquired_frames.erase(acquired_frames.begin() + kPageToEvict);
  auto new_frame = buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = kBufferPoolSize});

  for (uint16_t i = 0; i < kBufferPoolSize; ++i) {
    if (i == kPageToEvict) {
      ASSERT_EQ(frame_pool->pool_[i].created, 1);
      ASSERT_EQ(frame_pool->pool_[i].deleted, 1);
    } else {
      ASSERT_EQ(frame_pool->pool_[i].created, 1);
      ASSERT_EQ(frame_pool->pool_[i].deleted, 0);
    }
  }
}

TEST(BufferPool, InvalidatesDeletedPageAndReusesSlot) {
  constexpr uint64_t kPageSize = 32;
  auto file = std::make_shared<SlicedFile>(kPageSize, std::make_shared<MemoryFile>());
  file->AppendPage();
  file->AppendPage();
  auto buffer_pool = MakeBufferPool(std::make_shared<FileFrameProvider>(file), 2);
  auto pinned = buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = 0});
  const FrameId last_page{.table_id = 0, .page_id = 1};

  for (uint8_t value = 1; value <= 3; ++value) {
    auto frame = buffer_pool->GetFrame(last_page);
    ASSERT_NE(frame, nullptr);
    EXPECT_EQ(frame->Data()[0], 0);
    frame->MarkDirty();
    frame->Data()[0] = value;
    frame.reset();

    buffer_pool->Invalidate(last_page);
    file->Truncate(1);
    EXPECT_EQ(buffer_pool->GetFrame(last_page), nullptr);
    buffer_pool->Invalidate(last_page);
    file->AppendPage();
  }

  auto recreated = buffer_pool->GetFrame(last_page);
  ASSERT_NE(recreated, nullptr);
  EXPECT_EQ(recreated->Data()[0], 0);
  EXPECT_EQ(buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = 0}), pinned);
  recreated.reset();
  pinned.reset();
  buffer_pool.reset();
  EXPECT_EQ(file->PageCount(), 2);
  EXPECT_EQ(file->ReadPage(1), std::vector<uint8_t>(kPageSize, 0));
}

TEST(BufferPool, InvalidateRejectsFrameInUse) {
  constexpr uint64_t kPageSize = 32;
  auto file = std::make_shared<SlicedFile>(kPageSize, std::make_shared<MemoryFile>());
  file->AppendPage();
  auto buffer_pool = MakeBufferPool(std::make_shared<FileFrameProvider>(file), 2);
  const FrameId page{.table_id = 0, .page_id = 0};

  auto held = buffer_pool->GetFrame(page);
  EXPECT_ANY_THROW(buffer_pool->Invalidate(page));
  EXPECT_EQ(buffer_pool->GetFrame(page), held);
}

TEST(BufferPool, InvalidatedSlotIsUsedBeforeEvictingLivePage) {
  auto frame_pool = std::make_shared<FrameProvider>(8);
  auto buffer_pool = MakeBufferPool(frame_pool, 3);
  auto get = [&](uint16_t page) { buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = page}); };

  for (uint16_t page = 0; page < 4; ++page) {
    get(page);
  }
  buffer_pool->Invalidate(FrameId{.table_id = 0, .page_id = 3});
  get(4);

  const uint32_t reads_of_page_1 = frame_pool->pool_[1].created;
  const uint32_t reads_of_page_2 = frame_pool->pool_[2].created;
  get(1);
  get(2);
  EXPECT_EQ(frame_pool->pool_[1].created, reads_of_page_1);
  EXPECT_EQ(frame_pool->pool_[2].created, reads_of_page_2);
}

TEST(BufferPool, PopularFrameSurvivesModerateScan) {
  constexpr uint16_t kTotalFrames = 12;
  constexpr uint16_t kQueriesToPopularPage = 10;
  constexpr uint16_t kBufferPoolSize = 4;
  constexpr std::array<uint16_t, 3> kPopularPages = {0, 5, 9};

  auto frame_pool = std::make_shared<FrameProvider>(kTotalFrames);
  std::shared_ptr<IBufferPool> buffer_pool = MakeBufferPool(frame_pool, kBufferPoolSize);

  for (uint16_t iter = 0; iter < kPopularPages.size(); ++iter) {
    uint16_t popular_page = kPopularPages[iter];

    for (uint16_t i = 0; i < kQueriesToPopularPage; ++i) {
      buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = popular_page});
    }

    uint32_t creations_of_popular_page = frame_pool->pool_[popular_page].created;

    for (uint16_t i = 0; i < kBufferPoolSize; ++i) {
      uint16_t page = (popular_page + 1 + i) % kTotalFrames;
      buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = page});
    }

    buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = popular_page});
    uint32_t creations_of_popular_page_after_scan = frame_pool->pool_[popular_page].created;

    ASSERT_EQ(creations_of_popular_page, creations_of_popular_page_after_scan)
        << "moderate access pattern removed popular page from cache, iter = " << iter;
  }
}

TEST(BufferPool, HandlesMillionAccessesWithinTimeLimit) {
  class TinyFrameProvider : public IFrameProvider {
   public:
    std::shared_ptr<IFrame> GetFrame(FrameId) override {
      return std::make_shared<MemoryFrame>(std::vector<uint8_t>(8, 0));
    }
  };

  constexpr uint64_t kPoolSize = 100'000;
  constexpr uint64_t kAccesses = 1'000'000;
  auto buffer_pool = MakeBufferPool(std::make_shared<TinyFrameProvider>(), kPoolSize);
  for (uint64_t page_id = 0; page_id < kPoolSize; ++page_id) {
    ASSERT_NE(buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = page_id}), nullptr);
  }

  // A working set twice the pool size exercises both cache hits and eviction.
  std::mt19937 random(2101);
  std::uniform_int_distribution<uint64_t> page(0, 2 * kPoolSize - 1);
  const auto start = std::chrono::steady_clock::now();
  for (uint64_t i = 0; i < kAccesses; ++i) {
    ASSERT_NE(buffer_pool->GetFrame(FrameId{.table_id = 0, .page_id = page(random)}), nullptr);
    // Stop slow implementations early instead of running all million accesses.
    if ((i + 1) % 1000 == 0) {
      const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
      ASSERT_LT(elapsed.count(), 10.0);
    }
  }
}

}  // namespace

}  // namespace db
