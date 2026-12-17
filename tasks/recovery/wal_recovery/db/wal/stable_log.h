#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace db {

class StableLog {
 public:
  explicit StableLog(const std::string& wal_file);
  ~StableLog();

  StableLog(const StableLog&) = delete;
  StableLog& operator=(const StableLog&) = delete;

  void Append(const std::vector<uint8_t>& data);
  std::vector<uint8_t> ReadAll() const;
  void Truncate();

 private:
  std::string wal_file_;
  int fd_ = -1;
};

}  // namespace db
