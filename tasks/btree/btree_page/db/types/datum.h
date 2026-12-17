#pragma once

#include <cstdint>
#include <string>
#include <variant>

namespace db {

using Datum = std::variant<int64_t, std::string>;

inline Datum DatumStoreInt64(int64_t value) { return Datum(value); }
inline int64_t DatumLoadInt64(Datum datum) { return std::get<int64_t>(datum); }

inline Datum DatumStoreString(std::string value) { return Datum(std::move(value)); }
inline std::string DatumLoadString(Datum datum) { return std::get<std::string>(std::move(datum)); }

}  // namespace db
