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

#include <algorithm>
#include <cmath>

class AutogainGuard {
 public:
  auto advance_gap(double gap_seconds, double reset_seconds) -> bool {
    const double gap = (std::isfinite(gap_seconds) && gap_seconds > 0.0) ? gap_seconds : 0.0;
    const double reset_sec = (std::isfinite(reset_seconds) && reset_seconds > 0.0) ? reset_seconds : 0.0;

    if (reset_sec <= 0.0) {
      silent_seconds = 0.0;
      return false;
    }

    if (has_history && gap > 0.0) {
      silent_seconds += gap;

      if (silent_seconds + k_time_epsilon >= reset_sec) {
        reset();
        return true;
      }
    }

    return false;
  }

  auto advance(double block_seconds,
               double gap_seconds,
               bool audible,
               double minimum_seconds,
               double reset_seconds) -> bool {
    const double block = (std::isfinite(block_seconds) && block_seconds > 0.0) ? block_seconds : 0.0;
    const double min_sec = (std::isfinite(minimum_seconds) && minimum_seconds > 0.0) ? minimum_seconds : 0.0;
    const double reset_sec = (std::isfinite(reset_seconds) && reset_seconds > 0.0) ? reset_seconds : 0.0;

    bool reset_triggered = advance_gap(gap_seconds, reset_sec);

    const double audible_before_block = audible_seconds;

    if (audible) {
      silent_seconds = 0.0;
      audible_seconds += block;
      has_history = true;
    } else if (has_history && reset_sec > 0.0) {
      silent_seconds += block;

      if (silent_seconds + k_time_epsilon >= reset_sec) {
        reset();
        reset_triggered = true;
      }
    }

    boost_allowed = (min_sec <= 0.0) || (!reset_triggered && (audible_before_block + k_time_epsilon >= min_sec));

    return reset_triggered;
  }

  [[nodiscard]] auto limit(double linear_gain, bool max_gain_enabled, double max_db) const -> double {
    double result = linear_gain;

    if (!boost_allowed && result > 1.0) {
      result = 1.0;
    }

    if (max_gain_enabled && std::isfinite(max_db)) {
      const double max_linear = (max_db == 0.0) ? 1.0 : std::pow(10.0, max_db / 20.0);

      if (result > max_linear) {
        result = max_linear;
      }
    }

    return result;
  }

  void sync_minimum(double minimum_seconds) {
    const double min_sec = (std::isfinite(minimum_seconds) && minimum_seconds > 0.0) ? minimum_seconds : 0.0;

    boost_allowed = (min_sec <= 0.0) || (audible_seconds + k_time_epsilon >= min_sec);
  }

  void reset() {
    audible_seconds = 0.0;
    silent_seconds = 0.0;
    has_history = false;
    boost_allowed = false;
  }

 private:
  static constexpr double k_time_epsilon = 1e-9;

  double audible_seconds = 0.0;
  double silent_seconds = 0.0;
  bool has_history = false;
  bool boost_allowed = false;
};
