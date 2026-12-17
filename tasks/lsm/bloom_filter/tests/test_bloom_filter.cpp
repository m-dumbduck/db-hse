#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <set>
#include <vector>

#include "db/access/lsm/bloom_filter.h"

namespace db::lsm {
namespace {

class BloomFilterTest : public ::testing::Test {
 protected:
  void SetUp() override { deserializer = MakeFilterDeserializer(); }

  std::unique_ptr<IFilterDeserializer> deserializer;

  UserKey GenerateRandomKey(std::mt19937& rng, int min_len = 7, int max_len = 11) {
    std::uniform_int_distribution<int> len_dist(min_len, max_len);
    std::uniform_int_distribution<uint8_t> byte_dist(0, 255);

    int length = len_dist(rng);
    UserKey key;
    key.reserve(length);
    for (int i = 0; i < length; i++) {
      key.push_back(byte_dist(rng));
    }
    return key;
  }
};

TEST_F(BloomFilterTest, SpecificParameters) {
  struct Configuration {
    int32_t keys;
    int32_t bits;
    int32_t hash_functions;
    int32_t num_tries;
  };

  constexpr Configuration kConfigurations[] = {
      Configuration{.keys = 10000, .bits = 40000, .hash_functions = 3, .num_tries = 100000},
      Configuration{.keys = 10000, .bits = 40000, .hash_functions = 2, .num_tries = 100000},
      Configuration{.keys = 10000, .bits = 40000, .hash_functions = 1, .num_tries = 100000},
      Configuration{.keys = 10000, .bits = 10000, .hash_functions = 1, .num_tries = 100000},
      Configuration{.keys = 10000, .bits = 10000, .hash_functions = 1, .num_tries = 100000},
      Configuration{.keys = 10000, .bits = 100000, .hash_functions = 6, .num_tries = 1000000}};

  for (const auto& [num_keys, bit_count, hash_count, num_tries] : kConfigurations) {
    std::cerr << "Test parameters: " << num_keys << " keys, " << bit_count << " bits, " << hash_count
              << " hash functions" << std::endl;

    std::mt19937 rng(42);

    auto builder = MakeFilterBuilder(bit_count, hash_count);
    std::vector<UserKey> added_keys;
    std::set<UserKey> added_keys_set;

    for (int i = 0; i < num_keys; i++) {
      UserKey key = GenerateRandomKey(rng);
      while (added_keys_set.count(key) > 0) {
        key = GenerateRandomKey(rng);
      }
      added_keys_set.insert(key);
      builder->Add(key);
      added_keys.push_back(key);
    }

    auto serialized = builder->Serialize();
    auto filter = deserializer->Deserialize(serialized);

    for (const auto& key : added_keys) {
      ASSERT_TRUE(filter->MayContain(key)) << "False negative for key";
    }

    int false_positives = 0;

    for (int i = 0; i < num_tries; i++) {
      UserKey test_key = GenerateRandomKey(rng);
      while (added_keys_set.count(test_key) > 0) {
        test_key = GenerateRandomKey(rng);
      }

      if (filter->MayContain(test_key)) {
        false_positives++;
      }
    }

    double actual_fp_rate = static_cast<double>(false_positives) / num_tries;

    double theoretical_fp = std::pow(1 - std::exp(-static_cast<double>(hash_count) * num_keys / bit_count), hash_count);

    EXPECT_LT(actual_fp_rate, theoretical_fp * 1.05) << "FP rate too high: " << actual_fp_rate;
  }
}

TEST_F(BloomFilterTest, EmptyAndBinaryKeys) {
  auto builder = MakeFilterBuilder(128, 7);
  builder->Add(UserKey{});
  builder->Add(UserKey{0, 255});
  builder->Add(UserKey{1, 2, 3});
  auto filter = deserializer->Deserialize(builder->Serialize());
  EXPECT_TRUE(filter->MayContain(UserKey{}));
  EXPECT_TRUE(filter->MayContain(UserKey{0, 255}));
  EXPECT_TRUE(filter->MayContain(UserKey{1, 2, 3}));
}

TEST_F(BloomFilterTest, EmptyFilter) {
  auto builder = MakeFilterBuilder(64, 7);
  auto filter = deserializer->Deserialize(builder->Serialize());
  EXPECT_FALSE(filter->MayContain(UserKey{}));
  EXPECT_FALSE(filter->MayContain(UserKey{1}));
}

}  // namespace
}  // namespace db::lsm
