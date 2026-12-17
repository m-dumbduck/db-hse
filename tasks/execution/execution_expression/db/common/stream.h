#pragma once

#include <memory>
#include <optional>
#include <vector>

namespace db {

template <typename T>
class IStream {
 public:
  virtual std::optional<T> Next() = 0;

  virtual ~IStream() = default;
};

template <typename T>
std::vector<T> Drain(std::shared_ptr<IStream<T>> s) {
  std::vector<T> result;
  for (auto t = s->Next(); t != std::nullopt; t = s->Next()) {
    result.emplace_back(*t);
  }

  return result;
}

}  // namespace db
