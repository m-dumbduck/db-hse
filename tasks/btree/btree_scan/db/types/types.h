#pragma once

#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace db {

using TableId = uint16_t;
using TypeId = int32_t;

namespace type_id {
constexpr int32_t kInt64 = 0;
constexpr int32_t kString = 1;
}  // namespace type_id

class Schema {
 public:
  explicit Schema(std::vector<TypeId> types) : types_(std::move(types)) {}

  const std::vector<TypeId>& GetTypes() const { return types_; }
  size_t Size() const { return types_.size(); }
  TypeId GetType(size_t index) const { return types_.at(index); }

 private:
  std::vector<TypeId> types_;
};

struct Field {
  std::string name;
  TypeId type;
};

class NamedSchema {
 public:
  explicit NamedSchema(std::vector<Field> fields) : fields_(std::move(fields)) {
    for (size_t i = 0; i < fields_.size(); ++i) {
      const auto& field = fields_[i];
      if (name_to_index_.contains(field.name)) {
        throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": schema contains same name multiple times");
      }
      name_to_index_[field.name] = i;
    }
  }

  const std::vector<Field>& GetFields() const { return fields_; }
  size_t Size() const { return fields_.size(); }
  const Field& GetField(size_t index) const { return fields_.at(index); }
  size_t IndexByName(const std::string& name) const { return name_to_index_.at(name); }

  Schema ToUnnamedSchema() const {
    std::vector<TypeId> types;
    for (const auto& field : fields_) {
      types.emplace_back(field.type);
    }

    return Schema(std::move(types));
  }

 private:
  std::vector<Field> fields_;

  std::map<std::string, size_t> name_to_index_;
};

namespace debug {

std::string ToString(TypeId type_id);
std::string ToString(const Field& field);
std::string ToString(const NamedSchema& schema);

}  // namespace debug

}  // namespace db
