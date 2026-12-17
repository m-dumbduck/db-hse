#include "db/types/types.h"

#include <sstream>
#include <stdexcept>

namespace db {

namespace debug {

std::string ToString(TypeId id) {
  switch (id) {
    case type_id::kString:
      return "str";
    case type_id::kInt64:
      return "int64";
    default:
      throw std::runtime_error(std::string(__PRETTY_FUNCTION__) + ": unexpected type " + std::to_string(id));
  }
}

std::string ToString(const Field& field) {
  std::stringstream ss;
  ss << field.name << ": " << ToString(field.type);
  return ss.str();
}

std::string ToString(const NamedSchema& schema) {
  std::stringstream ss;
  ss << "[";
  for (size_t i = 0; i < schema.Size(); ++i) {
    if (i != 0) {
      ss << ", ";
    }
    ss << "(" << ToString(schema.GetField(i)) << ")";
  }
  ss << "]";
  return ss.str();
}

}  // namespace debug

}  // namespace db
