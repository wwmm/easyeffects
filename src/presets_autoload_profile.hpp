/**
 * Copyright © 2017-2026 Wellington Wallace
 *
 * This file is part of Easy Effects.
 *
 * Easy Effects is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Easy Effects is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Easy Effects. If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <optional>

namespace presets {

inline auto read_autoload_profile(const std::filesystem::path& path) -> std::optional<nlohmann::json> {
  std::ifstream input(path);
  if (!input) {
    return std::nullopt;
  }

  auto profile = nlohmann::json::parse(input, nullptr, false);
  if (!profile.is_object()) {
    return std::nullopt;
  }

  for (const auto* key : {"device", "device-description", "device-profile", "preset-name"}) {
    const auto value = profile.find(key);
    if (value != profile.end() && !value->is_string()) {
      return std::nullopt;
    }
  }

  return profile;
}

}  // namespace presets
