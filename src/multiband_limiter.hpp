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

#include <pipewire/proxy.h>
#include <qlist.h>
#include <qqmlintegration.h>
#include <qtmetamacros.h>
#include <sys/types.h>
#include <QString>
#include <span>
#include <string>
#include <vector>
#include "easyeffects_db_multiband_limiter.h"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"
#include "tags_multiband_limiter.hpp"

class MultibandLimiter : public PluginBase {
  Q_OBJECT
  QML_NAMED_ELEMENT(BackendMultibandLimiter)
  QML_UNCREATABLE("Use the c++ instance")

 public:
  MultibandLimiter(const std::string& tag, pw::Manager* pipe_manager, PipelineType pipe_type, QString instance_id);
  MultibandLimiter(const MultibandLimiter&) = delete;
  auto operator=(const MultibandLimiter&) -> MultibandLimiter& = delete;
  MultibandLimiter(const MultibandLimiter&&) = delete;
  auto operator=(const MultibandLimiter&&) -> MultibandLimiter& = delete;
  ~MultibandLimiter() override;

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

  void update_probe_links() override;

  Q_INVOKABLE [[nodiscard]] float getMainReductionLeft() const;
  Q_INVOKABLE [[nodiscard]] float getMainReductionRight() const;

  Q_INVOKABLE [[nodiscard]] QList<double> getFrequencyRangeEnd() const;

  Q_INVOKABLE [[nodiscard]] QList<double> getBandInputGain() const;

  Q_INVOKABLE [[nodiscard]] QList<double> getBandReductionLeft() const;
  Q_INVOKABLE [[nodiscard]] QList<double> getBandReductionRight() const;

 private:
  uint latency_n_frames = 0U;

  bool ready = false;

  static constexpr uint n_bands = tags::multiband_limiter::n_bands;

  DbMultibandLimiter* settings = nullptr;

  float main_reduction_l_port_value = 0.0F;
  float main_reduction_r_port_value = 0.0F;

  // Using double instead of float helps QML replace JS by C++ calls in the
  // plugin updateMeters() function
  QList<double> frequency_range_end, band_input_gain, band_reduction_left, band_reduction_right;

  std::vector<pw_proxy*> list_proxies;

  void update_sidechain_links();

  void bind_bands();
};
