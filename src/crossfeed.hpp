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

#include <bs2bclass.h>
#include <qqmlintegration.h>
#include <qtmetamacros.h>
#include <QString>
#include <cstddef>
#include <span>
#include <string>
#include <vector>
#include "easyeffects_db_crossfeed.h"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"

class Crossfeed : public PluginBase {
  Q_OBJECT
  QML_NAMED_ELEMENT(BackendCrossfeed)
  QML_UNCREATABLE("Use the c++ instance")

 public:
  Crossfeed(const std::string& tag, pw::Manager* pipe_manager, PipelineType pipe_type, QString instance_id);
  Crossfeed(const Crossfeed&) = delete;
  auto operator=(const Crossfeed&) -> Crossfeed& = delete;
  Crossfeed(const Crossfeed&&) = delete;
  auto operator=(const Crossfeed&&) -> Crossfeed& = delete;
  ~Crossfeed() override;

  void reset() override;

  void clear_data() override;

  void setup() override;

  void process(std::span<float>& left_in,
               std::span<float>& right_in,
               std::span<float>& left_out,
               std::span<float>& right_out) override;

  void process(std::span<float>& left_in,
               std::span<float>& right_in,
               std::span<float>& left_out,
               std::span<float>& right_out,
               std::span<float>& probe_left,
               std::span<float>& probe_right) override;

  auto get_latency_seconds() -> float override;

 private:
  /**
   * bs2b mixes both channels inside one call, so the crossfed part cannot be
   * delayed on its own. Each input channel therefore goes through its own bs2b
   * instance with the other channel muted: the "direct" output keeps the
   * highboost-filtered signal and the "cross" output holds the low-passed
   * signal meant for the opposite ear, which is delayed before being added.
   */

  std::vector<float> data_left;   // interleaved (L, 0) -> (direct L, cross L)
  std::vector<float> data_right;  // interleaved (0, R) -> (cross R, direct R)

  std::vector<float> delay_buffer_left;   // history of the cross signal from L
  std::vector<float> delay_buffer_right;  // history of the cross signal from R

  size_t delay_write_index = 0U;

  float delay_samples = 0.0F;

  bs2b_base bs2b_left;
  bs2b_base bs2b_right;

  DbCrossfeed* settings = nullptr;

  void set_fcut(int value);

  void set_feed(double value);

  void update_delay_samples();

  void allocate_delay_buffers();

  [[nodiscard]] auto read_delayed(const std::vector<float>& buffer) const -> float;
};
