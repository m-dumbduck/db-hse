#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace db {

// Bitmask stores n bits in ceil(n/8) bytes
// it is fine that Bitmask(8k) == Bitmask(8k + 1) == ... == Bitmask(8k + 7)
class Bitmask {
 public:
  explicit Bitmask(std::vector<uint8_t> bytes) : data_(std::move(bytes)) {}

  // all bits are set to false
  explicit Bitmask(size_t size) : data_((size + 7) / 8) {}

  void Set(size_t index, bool value) {
    uint8_t& byte = data_.at(index / 8);
    uint8_t bit = index % 8;
    byte = (byte & (~(1 << bit))) + (value ? (1 << bit) : 0);
  }

  bool Get(size_t index) const {
    uint8_t byte = data_.at(index / 8);
    uint8_t bit = index % 8;
    return byte & (1 << bit);
  }

  size_t SizeInBytes() const { return data_.size(); }

  const std::vector<uint8_t>& Bytes() const { return data_; }

  bool operator==(const Bitmask&) const = default;

 private:
  std::vector<uint8_t> data_;
};

}  // namespace db
