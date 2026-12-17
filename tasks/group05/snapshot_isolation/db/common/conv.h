#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace db {

inline std::string ToStr(const std::vector<uint8_t>& data) {
  std::string result(data.size(), '\0');
  std::memcpy(result.data(), data.data(), data.size());
  return result;
}

inline std::vector<uint8_t> FromStr(const std::string& data) {
  std::vector<uint8_t> result(data.size());
  std::memcpy(result.data(), data.data(), data.size());
  return result;
}

}  // namespace db
