#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

#include "db/concurrency/range/range_protection.h"

namespace db::concurrency {
namespace {

using Key = RangeProtection::Key;
using TransactionId = RangeProtection::TransactionId;

TEST(RangeProtection, Empty) {
  RangeProtection protection;

  EXPECT_EQ(protection.Size(), 0);
  EXPECT_TRUE(protection.FindAffectedTransactions(Key{10}, {1}).empty());
}

TEST(RangeProtection, UsesHalfOpenIntervals) {
  RangeProtection protection;
  TransactionId tx{1};
  protection.Protect(tx, {.left = Key{10}, .right = Key{20}});

  EXPECT_EQ(protection.FindAffectedTransactions(Key{10}, {9}), std::vector<TransactionId>{tx});
  EXPECT_EQ(protection.FindAffectedTransactions(Key{19}, {9}), std::vector<TransactionId>{tx});
  EXPECT_TRUE(protection.FindAffectedTransactions(Key{9}, {9}).empty());
  EXPECT_TRUE(protection.FindAffectedTransactions(Key{20}, {9}).empty());
}

TEST(RangeProtection, FindsNestedAndOverlappingIntervals) {
  RangeProtection protection;
  protection.Protect({1}, {.left = Key{0}, .right = Key{100}});
  protection.Protect({2}, {.left = Key{10}, .right = Key{20}});
  protection.Protect({3}, {.left = Key{15}, .right = Key{30}});
  protection.Protect({4}, {.left = Key{40}, .right = Key{50}});

  EXPECT_EQ(protection.FindAffectedTransactions(Key{16}, {9}), (std::vector<TransactionId>{{1}, {2}, {3}}));
  EXPECT_EQ(protection.FindAffectedTransactions(Key{35}, {9}), (std::vector<TransactionId>{{1}}));
  EXPECT_EQ(protection.FindAffectedTransactions(Key{45}, {9}), (std::vector<TransactionId>{{1}, {4}}));
}

TEST(RangeProtection, DuplicateProtectionIsIdempotent) {
  RangeProtection protection;
  protection.Protect({1}, {.left = Key{10}, .right = Key{20}});
  protection.Protect({1}, {.left = Key{10}, .right = Key{20}});

  EXPECT_EQ(protection.Size(), 1);
  EXPECT_EQ(protection.FindAffectedTransactions(Key{15}, {9}), (std::vector<TransactionId>{{1}}));
}

TEST(RangeProtection, FiltersWriterAndDeduplicatesReaders) {
  RangeProtection protection;
  protection.Protect({1}, {.left = Key{10}, .right = Key{30}});
  protection.Protect({1}, {.left = Key{20}, .right = Key{40}});
  protection.Protect({2}, {.left = Key{15}, .right = Key{25}});
  protection.Protect({3}, {.left = Key{0}, .right = Key{100}});

  EXPECT_EQ(protection.FindAffectedTransactions(Key{22}, {2}), (std::vector<TransactionId>{{1}, {3}}));
  EXPECT_EQ(protection.Size(), 4);
}

TEST(RangeProtection, ReleasesAllRangesOfTransaction) {
  RangeProtection protection;
  protection.Protect({1}, {.left = Key{0}, .right = Key{10}});
  protection.Protect({1}, {.left = Key{20}, .right = Key{30}});
  protection.Protect({2}, {.left = Key{0}, .right = Key{30}});

  protection.ReleaseTransaction({1});

  EXPECT_EQ(protection.Size(), 1);
  EXPECT_EQ(protection.FindAffectedTransactions(Key{5}, {9}), (std::vector<TransactionId>{{2}}));
  EXPECT_EQ(protection.FindAffectedTransactions(Key{25}, {9}), (std::vector<TransactionId>{{2}}));

  protection.ReleaseTransaction({1});
  protection.ReleaseTransaction({2});
  EXPECT_EQ(protection.Size(), 0);
}

TEST(RangeProtection, ComparesMultiByteKeysLexicographically) {
  RangeProtection protection;
  protection.Protect({1}, {.left = {1, 255}, .right = {2, 1}});

  EXPECT_EQ(protection.FindAffectedTransactions({2, 0}, {9}), (std::vector<TransactionId>{{1}}));
  EXPECT_TRUE(protection.FindAffectedTransactions({2, 1}, {9}).empty());
}

TEST(RangeProtection, MatchesLinearScan) {
  struct Entry {
    uint8_t left;
    uint8_t right;
    TransactionId transaction_id;
  };

  std::mt19937 random(42);
  RangeProtection protection;
  std::vector<Entry> entries;
  for (uint64_t index = 0; index < 2000; ++index) {
    uint8_t left = random() % 240;
    uint8_t right = left + 1 + random() % (255 - left);
    TransactionId transaction_id{static_cast<uint8_t>(index >> 8), static_cast<uint8_t>(index)};
    entries.push_back({.left = left, .right = right, .transaction_id = transaction_id});
    protection.Protect(transaction_id, {.left = Key{left}, .right = Key{right}});
  }

  for (uint16_t point = 0; point <= 255; ++point) {
    std::vector<TransactionId> expected;
    for (const Entry& entry : entries) {
      if (entry.left <= point && point < entry.right) {
        expected.push_back(entry.transaction_id);
      }
    }
    std::sort(expected.begin(), expected.end());

    EXPECT_EQ(protection.FindAffectedTransactions(Key{static_cast<uint8_t>(point)}, {9}), expected)
        << "point = " << point;
  }
}

}  // namespace
}  // namespace db::concurrency
