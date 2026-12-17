#include "db/access/lsm/bloom_filter.h"

#include <stdexcept>
#include <random>
#include <chrono>

#include "db/common/macro.h"

namespace db::lsm {

namespace {

constexpr uint64_t p = 1000000007;

uint64_t Hash(std::vector<uint8_t> key, uint64_t base) {
  uint64_t h = 0;
  for (uint64_t i = 0; i < key.size(); i++) {
    h = (h * p + key[i]) % base;
  }
  return h;
}


class Filter : public IFilter {
 public:
  Filter(size_t bit_count, size_t hash_count, std::vector<uint64_t> bases, std::vector<uint8_t> bits)
      : bit_count_(bit_count), hash_count_(hash_count), bases_(bases), bits_(bits) {
  } 

  bool MayContain(const UserKey& key) const {
    for (uint64_t base : bases_) {
      uint64_t bit_index = Hash(key, base) % bit_count_;
      if (!((bits_[bit_index / 8] >> (bit_index % 8)) & 1)) {
        return false;
      }
    }
    return true;
  }
 private:
  size_t bit_count_;
  size_t hash_count_;
  std::vector<uint64_t> bases_;
  std::vector<uint8_t> bits_;
};


class FilterBuilder : public IFilterBuilder {
 public:
  FilterBuilder(size_t bit_count, size_t hash_count) : bits_(bit_count, 0) {
    for (uint64_t base_index = 0; base_index < hash_count; base_index++) {
      std::mt19937 rnd(std::chrono::steady_clock::now().time_since_epoch().count());
      bases_.push_back(rnd());
    }
  }
  void Add(const UserKey& key) {
    for (uint64_t base : bases_) {
      bits_[Hash(key, base) % bits_.size()] = 1;
    }
  }
  std::vector<uint8_t> Serialize() {
    std::vector<uint8_t> output;
    output.resize(sizeof(uint64_t) * (2 + bases_.size()) + (bits_.size() + 7) / 8);
    uint64_t hash_count_ = bases_.size();
    uint64_t bit_count_ = bits_.size();
    memcpy(output.data(), &hash_count_, sizeof(uint64_t));
    memcpy(output.data() + sizeof(uint64_t), &bit_count_, sizeof(uint64_t));
    for (uint64_t i = 0; i < bases_.size(); i++) {
      memcpy(output.data() + (2 + i) * sizeof(uint64_t), &bases_[i], sizeof(uint64_t));
    }
    for (uint64_t i = 0; i < bits_.size(); i += 8) {
      uint8_t byte = 0;
      for (uint64_t j = 0; j < 8 && i + j < bits_.size(); j++) {
        byte |= bits_[i + j] << j;
      }
      memcpy(output.data() + (2 + bases_.size()) * sizeof(uint64_t) + (i / 8) * sizeof(uint8_t), &byte, sizeof(uint8_t));
    }
    return output;
  }

 private:
  std::vector<uint8_t> bits_;
  std::vector<uint64_t> bases_;
};

class FilterDeserializer : public IFilterDeserializer {
 public:
  std::unique_ptr<IFilter> Deserialize(const std::vector<uint8_t>& data) const {
    uint64_t hash_count_;
    uint64_t bit_count_;
    memcpy(&hash_count_, data.data(), sizeof(uint64_t));
    memcpy(&bit_count_, data.data() + sizeof(uint64_t), sizeof(uint64_t));
    std::vector<uint64_t> bases(hash_count_);
    for (uint64_t i = 0; i < hash_count_; i++) {
      memcpy(&bases[i], data.data() + (2 + i) * sizeof(uint64_t), sizeof(uint64_t));
    }
    std::vector<uint8_t> bits(data.begin() + (2 + hash_count_) * sizeof(uint64_t), data.end());
    return std::make_unique<Filter>(bit_count_, hash_count_, bases, bits);
  }
};


}

std::unique_ptr<IFilterBuilder> MakeFilterBuilder(size_t bit_count, size_t hash_count) {
  return std::make_unique<FilterBuilder>(bit_count, hash_count);
}

std::unique_ptr<IFilterDeserializer> MakeFilterDeserializer() {
  return std::make_unique<FilterDeserializer>();
}

}  // namespace db::lsm
