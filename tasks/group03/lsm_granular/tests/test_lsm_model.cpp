#include <gtest/gtest.h>

#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "db/access/lsm/lsm.h"
#include "db/access/lsm/sstable.h"
#include "db/access/lsm/types.h"
#include "tests/utils/lsm_utils.h"

namespace db::lsm {
namespace {

using Model = std::map<UserKey, Value>;

struct Config {
  std::string name;
  bool granular;
  uint32_t l0_capacity;
  uint64_t memtable_bytes;
  uint64_t max_sstable_size;
  uint32_t level_size_multiplier;
};

std::ostream& operator<<(std::ostream& out, const Config& config) { return out << config.name; }

class LsmModelTest : public testing::TestWithParam<Config> {};

UserKey KeyFromNumber(uint32_t number) {
  return UserKey{static_cast<uint8_t>(number >> 8), static_cast<uint8_t>(number)};
}

std::vector<std::pair<UserKey, Value>> ExpectedRange(const Model& model, const std::optional<UserKey>& start,
                                                     const std::optional<UserKey>& end) {
  std::vector<std::pair<UserKey, Value>> result;
  auto it = start.has_value() ? model.lower_bound(*start) : model.begin();
  for (; it != model.end() && (!end.has_value() || it->first < *end); ++it) {
    result.emplace_back(it->first, it->second);
  }
  return result;
}

// Random Put/Delete/Get/Scan/Flush/snapshot operations are checked against std::map. Snapshots remember a copy of
// the model and are verified after compactions have had a chance to garbage-collect old versions.
TEST_P(LsmModelTest, RandomOperationsMatchStdMap) {
  const Config& config = GetParam();
  auto provider = std::make_shared<TestVectorLevelsProvider>();
  auto factory = MakeSSTableFileFactory();

  std::unique_ptr<ILSM> lsm;
  if (config.granular) {
    lsm = MakeGranularLsm(GranularLsmOptions{.memtable_bytes = config.memtable_bytes,
                                             .l0_capacity = config.l0_capacity,
                                             .max_sstable_size = config.max_sstable_size,
                                             .level_size_multiplier = config.level_size_multiplier},
                          provider, factory);
  } else {
    lsm = MakeLsm(LsmOptions{.memtable_bytes = config.memtable_bytes,
                             .l0_capacity = config.l0_capacity,
                             .max_sstable_size = config.max_sstable_size,
                             .level_size_multiplier = config.level_size_multiplier},
                  provider, factory);
  }

  struct Snapshot {
    HistoryPin history;
    Model model;
  };

  std::mt19937 rng(12345);
  const uint32_t key_space = 600;
  const int operations = 12'000;
  Model model;
  std::vector<Snapshot> snapshots;

  auto random_key = [&] { return KeyFromNumber(rng() % key_space); };
  auto random_bound = [&]() -> std::optional<UserKey> {
    if (rng() % 5 == 0) {
      return std::nullopt;
    }
    return KeyFromNumber(rng() % (key_space + 20));
  };
  auto check_scan = [&](const Model& expected_model, uint64_t sequence_number) {
    auto start = random_bound();
    auto end = random_bound();
    if (start.has_value() && end.has_value() && *end < *start) {
      std::swap(start, end);
    }
    auto scan = lsm->Scan(start, end, sequence_number);
    ASSERT_EQ(CollectAll(*scan), ExpectedRange(expected_model, start, end));
  };

  for (int step = 0; step < operations; ++step) {
    SCOPED_TRACE("step " + std::to_string(step));
    // Operation mix: 9/20 Put, 3/20 Delete, 3/20 Get, one each of the rest.
    static const int kOperation[20] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 4, 5, 6, 7};
    switch (kOperation[rng() % 20]) {
      case 0: {
        UserKey key = random_key();
        Value value(rng() % 40 + 1, static_cast<uint8_t>(rng()));
        lsm->Put(key, value);
        model[key] = value;
        break;
      }
      case 1: {
        UserKey key = random_key();
        lsm->Delete(key);
        model.erase(key);
        break;
      }
      case 2: {
        UserKey key = random_key();
        auto it = model.find(key);
        auto actual = lsm->Get(key);
        if (it == model.end()) {
          ASSERT_FALSE(actual.has_value());
        } else {
          ASSERT_EQ(actual, it->second);
        }
        break;
      }
      case 3: {
        ASSERT_NO_FATAL_FAILURE(check_scan(model, std::numeric_limits<uint64_t>::max()));
        break;
      }
      case 4: {
        if (snapshots.size() < 4) {
          snapshots.push_back({lsm->PinHistory(), model});
        }
        break;
      }
      case 5: {
        if (!snapshots.empty()) {
          size_t index = rng() % snapshots.size();
          snapshots.erase(snapshots.begin() + index);
        }
        break;
      }
      case 6: {
        if (!snapshots.empty()) {
          const Snapshot& snapshot = snapshots[rng() % snapshots.size()];
          UserKey key = random_key();
          auto it = snapshot.model.find(key);
          auto actual = lsm->Get(key, snapshot.history.SequenceNumber());
          if (it == snapshot.model.end()) {
            ASSERT_FALSE(actual.has_value());
          } else {
            ASSERT_EQ(actual, it->second);
          }
          ASSERT_NO_FATAL_FAILURE(check_scan(snapshot.model, snapshot.history.SequenceNumber()));
        }
        break;
      }
      case 7: {
        if (rng() % 10 == 0) {
          lsm->Flush();
        }
        break;
      }
    }

    if (step % 500 == 0) {
      ASSERT_NO_FATAL_FAILURE(CheckInvariants(*provider, *factory, true));
    }
  }

  // Final full verification, including every snapshot that is still held.
  lsm->Flush();
  ASSERT_NO_FATAL_FAILURE(CheckInvariants(*provider, *factory, true));
  ASSERT_EQ(CollectAll(*lsm->Scan(std::nullopt, std::nullopt)), ExpectedRange(model, std::nullopt, std::nullopt));
  for (uint32_t number = 0; number < key_space; ++number) {
    UserKey key = KeyFromNumber(number);
    auto it = model.find(key);
    ASSERT_EQ(lsm->Get(key), it == model.end() ? std::nullopt : std::optional<Value>(it->second)) << number;
  }
  for (const Snapshot& snapshot : snapshots) {
    ASSERT_EQ(CollectAll(*lsm->Scan(std::nullopt, std::nullopt, snapshot.history.SequenceNumber())),
              ExpectedRange(snapshot.model, std::nullopt, std::nullopt));
  }
}

TEST_P(LsmModelTest, OnePinProtectsEveryIntermediateState) {
  const auto& config = GetParam();
  auto levels = std::make_shared<TestVectorLevelsProvider>();
  auto serializer = MakeSSTableFileFactory();
  LsmOptions options{.memtable_bytes = config.memtable_bytes,
                     .l0_capacity = config.l0_capacity,
                     .max_sstable_size = config.max_sstable_size,
                     .level_size_multiplier = config.level_size_multiplier};
  auto lsm = config.granular ? MakeGranularLsm(options, levels, serializer) : MakeLsm(options, levels, serializer);
  auto history = lsm->PinHistory();
  Model model;
  std::vector<Model> states{model};
  for (uint8_t i = 1; i <= 80; ++i) {
    auto key = KeyFromNumber(i % 5);
    if (i % 3 == 0) {
      lsm->Delete(key);
      model.erase(key);
    } else {
      lsm->Put(key, Value{i});
      model[key] = Value{i};
    }
    states.push_back(model);
    lsm->Flush();
  }
  for (size_t sequence = 0; sequence < states.size(); ++sequence) {
    EXPECT_EQ(CollectAll(*lsm->Scan(std::nullopt, std::nullopt, sequence)),
              ExpectedRange(states[sequence], std::nullopt, std::nullopt))
        << sequence;
  }
  ASSERT_NO_FATAL_FAILURE(CheckInvariants(*levels, *serializer, true));
}

INSTANTIATE_TEST_SUITE_P(Configs, LsmModelTest,
                         testing::Values(Config{"simple_small_files", false, 2, 2048, 1024, 2},
                                         Config{"simple_wide_l0", false, 4, 1024, 2048, 3},
                                         Config{"granular_small_files", true, 2, 1024, 1024, 2},
                                         Config{"granular_wide_l0", true, 4, 2048, 2048, 3}),
                         [](const testing::TestParamInfo<Config>& info) { return info.param.name; });

}  // namespace
}  // namespace db::lsm
