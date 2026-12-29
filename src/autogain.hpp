/**
 * Copyright © 2017-2027 Wellington Wallace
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

#include <ebur128.h>
#include <qqmlintegration.h>
#include <qtmetamacros.h>
#include <sys/types.h>
#include <QString>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include "autogain_guard.hpp"
#include "easyeffects_db_autogain.h"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"

class Autogain : public PluginBase {
  Q_OBJECT
  QML_NAMED_ELEMENT(BackendAutogain)
  QML_UNCREATABLE("Use the c++ instance")

 public:
  Autogain(const std::string& tag, pw::Manager* pipe_manager, PipelineType pipe_type, QString instance_id);
  Autogain(const Autogain&) = delete;
  auto operator=(const Autogain&) -> Autogain& = delete;
  Autogain(const Autogain&&) = delete;
  auto operator=(const Autogain&&) -> Autogain& = delete;
  ~Autogain() override;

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

  Q_INVOKABLE [[nodiscard]] float getMomentaryLevel() const;

  Q_INVOKABLE [[nodiscard]] float getShorttermLevel() const;

  Q_INVOKABLE [[nodiscard]] float getIntegratedLevel() const;

  Q_INVOKABLE [[nodiscard]] float getRelativeLevel() const;

  Q_INVOKABLE [[nodiscard]] float getRangeLevel() const;

  Q_INVOKABLE [[nodiscard]] float getLoudnessLevel() const;

  Q_INVOKABLE [[nodiscard]] float getOutputGainLevel() const;

  Q_INVOKABLE void resetHistory();

 private:
  bool ebur128_ready = false;

  uint old_rate = 0U;
  uint configured_rate = 0U;
  uint configured_n_samples = 0U;

  double momentary = 0.0;
  double shortterm = 0.0;
  double global = 0.0;
  double relative = 0.0;
  double range = 0.0;
  double loudness = 0.0;
  double internal_output_gain = 1.0;
  double prev_gain = 1.0;
  double block_time = 0.0;
  double last_block_time = 0.0;
  uint64_t ebur_measured_frames = 0U;
  double silence_elapsed_seconds = 0.0;
  bool has_audible_history = false;
  bool partial_window_correction_armed = false;
  double attack_time = 0.1;   // seconds
  double release_time = 0.4;  // seconds
  double attack_coeff = 1.0F;
  double release_coeff = 1.0F;

  std::vector<float> data;

  ebur128_state* ebur_state = nullptr;

  AutogainGuard guard;
  std::optional<std::chrono::steady_clock::time_point> last_process_time;

  static constexpr double k_gap_epsilon = 1e-9;
  static constexpr double k_ebur128_momentary_window = 0.4;
  static constexpr double k_ebur128_shortterm_window = 3.0;
  static constexpr uint64_t k_reinit_stop_bit = 1ULL;
  static constexpr uint64_t k_reinit_epoch_step = 2ULL;

  std::atomic<uint64_t> reinit_state{0U};
  std::atomic<uint64_t> pending_format{0U};
  std::atomic<int> max_history_seconds{15};
  std::atomic<double> min_history_seconds{0.0};
  std::atomic<bool> max_gain_enabled{false};
  std::atomic<double> max_gain_db_limit{0.0};
  std::atomic<double> reset_after_silence_seconds{0.0};
  std::thread reinit_worker;

  DbAutogain* settings = nullptr;

  static auto create_ebur128(uint target_rate, uint target_n_samples, int max_history) -> ebur128_state*;

  void reinit_worker_loop();

  void request_ebur128_reinit_locked(uint target_rate, uint target_n_samples);

  void sync_guard_settings();

  void apply_guard_limits();

  void clear_positive_gain();

  void set_maximum_history(const int& seconds);
};
