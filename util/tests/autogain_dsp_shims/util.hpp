#pragma once
#include <cmath>
#include <string>

namespace util {

constexpr float minimum_db_level = -100.0F;
constexpr double minimum_db_d_level = -100.0;
constexpr double minimum_linear_d_level = 0.00001;

inline auto linear_to_db(const double& amp) -> float {
  if (amp >= minimum_linear_d_level) {
    return static_cast<float>(20.0 * std::log10(amp));
  }
  return minimum_db_level;
}

inline auto linear_to_db(const float& amp) -> float {
  return linear_to_db(static_cast<double>(amp));
}

inline auto db_to_linear(const float& db) -> float {
  return std::pow(10.0F, db / 20.0F);
}

inline void debug(const std::string&) {}
inline void warning(const std::string&) {}

}  // namespace util
