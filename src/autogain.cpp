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

#include "autogain.hpp"
#include <ebur128.h>
#include <qtypes.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <mutex>
#include <numbers>
#include <span>
#include <string>
#include <thread>
#include "db_manager.hpp"
#include "easyeffects_db_autogain.h"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"
#include "tags_plugin_name.hpp"
#include "util.hpp"

Autogain::Autogain(const std::string& tag, pw::Manager* pipe_manager, PipelineType pipe_type, QString instance_id)
    : PluginBase(tag,
                 tags::plugin_name::BaseName::autogain,
                 tags::plugin_package::Package::ebur128,
                 instance_id,
                 pipe_manager,
                 pipe_type),
      settings(
          db::Manager::self().get_plugin_db<DbAutogain>(pipe_type,
                                                        tags::plugin_name::BaseName::autogain + "#" + instance_id)) {
  // bypass, input and output gain controls

  init_common_controls<DbAutogain>(settings);

  // specific plugin controls

  sync_guard_settings();
  guard.sync_minimum(min_history_seconds.load(std::memory_order_relaxed));

  reinit_worker = std::thread(&Autogain::reinit_worker_loop, this);

  connect(settings, &DbAutogain::maximumHistoryChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    const int seconds = settings->maximumHistory();
    max_history_seconds.store(seconds, std::memory_order_release);
    set_maximum_history(seconds);
  });

  connect(settings, &DbAutogain::minimumHistoryChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    min_history_seconds.store(static_cast<double>(settings->minimumHistory()), std::memory_order_release);
    apply_guard_limits();
  });

  connect(settings, &DbAutogain::maximumGainChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    max_gain_db_limit.store(settings->maximumGain(), std::memory_order_release);
    apply_guard_limits();
  });

  connect(settings, &DbAutogain::resetAfterSilenceChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    const double reset_seconds = static_cast<double>(settings->resetAfterSilence());
    reset_after_silence_seconds.store(reset_seconds, std::memory_order_release);

    if (reset_seconds <= 0.0) {
      last_process_time.reset();
    }
  });
}

Autogain::~Autogain() {
  stop_worker();

  reinit_state.fetch_or(k_reinit_stop_bit, std::memory_order_release);
  reinit_state.notify_one();

  if (reinit_worker.joinable()) {
    reinit_worker.join();
  }

  std::scoped_lock<std::mutex> lock(data_mutex);

  ebur128_ready = false;

  if (connected_to_pw) {
    disconnect_from_pw();
  }

  settings->disconnect();

  if (ebur_state != nullptr) {
    ebur128_destroy(&ebur_state);
  }

  util::debug(std::format("{}{} destroyed", log_tag, name.toStdString()));
}

void Autogain::reset() {
  settings->setDefaults();

  std::scoped_lock<std::mutex> lock(data_mutex);

  sync_guard_settings();
  apply_guard_limits();

  if (reset_after_silence_seconds.load(std::memory_order_relaxed) <= 0.0) {
    last_process_time.reset();
  }
}

void Autogain::clear_data() {
  setup();
}

auto Autogain::create_ebur128(uint target_rate, uint target_n_samples, int max_history) -> ebur128_state* {
  if (target_n_samples == 0U || target_rate == 0U) {
    return nullptr;
  }

  auto* state =
      ebur128_init(2U, target_rate, EBUR128_MODE_S | EBUR128_MODE_I | EBUR128_MODE_LRA | EBUR128_MODE_SAMPLE_PEAK);

  if (state == nullptr) {
    return nullptr;
  }

  ebur128_set_channel(state, 0U, EBUR128_LEFT);
  ebur128_set_channel(state, 1U, EBUR128_RIGHT);
  ebur128_set_max_history(state, static_cast<ulong>(max_history) * 1000UL);

  return state;
}

void Autogain::reinit_worker_loop() {
  uint64_t observed_state = 0U;

  while (true) {
    reinit_state.wait(observed_state, std::memory_order_acquire);

    const uint64_t current_state = reinit_state.load(std::memory_order_acquire);

    if ((current_state & k_reinit_stop_bit) != 0U) {
      return;
    }

    const uint req_rate = pending_rate.load(std::memory_order_acquire);
    const uint req_n_samples = pending_n_samples.load(std::memory_order_acquire);
    const int req_max_history = max_history_seconds.load(std::memory_order_acquire);

    ebur128_state* new_state = create_ebur128(req_rate, req_n_samples, req_max_history);
    ebur128_state* old_state = nullptr;

    {
      std::scoped_lock<std::mutex> lock(data_mutex);

      if (reinit_state.load(std::memory_order_acquire) == current_state && new_state != nullptr) {
        old_state = ebur_state;
        ebur_state = new_state;
        new_state = nullptr;
        old_rate = req_rate;
        set_maximum_history(max_history_seconds.load(std::memory_order_relaxed));
        ebur128_ready = true;
      }
    }

    if (old_state != nullptr) {
      ebur128_destroy(&old_state);
    }

    if (new_state != nullptr) {
      ebur128_destroy(&new_state);
    }

    observed_state = current_state;
  }
}

void Autogain::request_ebur128_reinit() {
  ebur128_ready = false;

  pending_rate.store(rate, std::memory_order_relaxed);
  pending_n_samples.store(n_samples, std::memory_order_relaxed);
  reinit_state.fetch_add(k_reinit_epoch_step, std::memory_order_release);
  reinit_state.notify_one();
}

void Autogain::sync_guard_settings() {
  max_history_seconds.store(settings->maximumHistory(), std::memory_order_release);
  min_history_seconds.store(static_cast<double>(settings->minimumHistory()), std::memory_order_release);
  max_gain_db_limit.store(settings->maximumGain(), std::memory_order_release);
  reset_after_silence_seconds.store(static_cast<double>(settings->resetAfterSilence()), std::memory_order_release);
}

void Autogain::apply_guard_limits() {
  guard.sync_minimum(min_history_seconds.load(std::memory_order_relaxed));

  const double max_gain_db = max_gain_db_limit.load(std::memory_order_relaxed);

  internal_output_gain = guard.limit(internal_output_gain, max_gain_db);
  prev_gain = guard.limit(prev_gain, max_gain_db);
}

void Autogain::clear_positive_gain() {
  prev_gain = std::min(prev_gain, 1.0);
  internal_output_gain = std::min(internal_output_gain, 1.0);
}

void Autogain::set_maximum_history(const int& seconds) {
  if (ebur_state == nullptr) {
    return;
  }

  // The value given to ebur128_set_max_history must be in milliseconds

  ebur128_set_max_history(ebur_state, static_cast<ulong>(seconds) * 1000UL);
}

void Autogain::setup() {
  if (rate == 0 || n_samples == 0) {
    // Some signals may be emitted before PipeWire calls our setup function
    return;
  }

  std::scoped_lock<std::mutex> lock(data_mutex);

  block_time = static_cast<double>(n_samples) / static_cast<double>(rate);

  attack_coeff = std::exp(-block_time / attack_time);
  release_coeff = std::exp(-block_time / release_time);

  if (2U * static_cast<size_t>(n_samples) != data.size()) {
    data.resize(static_cast<size_t>(n_samples) * 2U);
  }

  // There is no need to reset libebur128 when n_samples change.
  // Only rate changes matter for it.

  if (ebur128_ready && rate == old_rate) {
    return;
  }

  guard.reset();
  apply_guard_limits();
  last_process_time.reset();

  request_ebur128_reinit();
}

void Autogain::process(std::span<float>& left_in,
                       std::span<float>& right_in,
                       std::span<float>& left_out,
                       std::span<float>& right_out) {
  std::scoped_lock<std::mutex> lock(data_mutex);

  if (bypass) {
    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    return;
  }

  if (input_gain != 1.0F) {
    apply_gain(left_in, right_in, input_gain);
  }

  const double min_history = min_history_seconds.load(std::memory_order_relaxed);
  const double max_gain_db = max_gain_db_limit.load(std::memory_order_relaxed);
  const double reset_after_silence = reset_after_silence_seconds.load(std::memory_order_relaxed);

  const auto now = std::chrono::steady_clock::now();
  double gap_seconds = 0.0;

  if (last_process_time.has_value()) {
    const double elapsed = std::chrono::duration<double>(now - *last_process_time).count();

    if (elapsed > 2.0 * block_time) {
      gap_seconds = std::max(0.0, elapsed - block_time);
    }
  }

  last_process_time = now;

  if (!ebur128_ready) {
    guard.sync_minimum(min_history);

    const double limited_gain = guard.limit(internal_output_gain, max_gain_db);
    internal_output_gain = limited_gain;
    prev_gain = guard.limit(prev_gain, max_gain_db);

    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    const float final_gain = static_cast<float>(limited_gain) * output_gain;

    if (final_gain != 1.0F) {
      apply_gain(left_out, right_out, final_gain);
    }

    return;
  }

  float block_peak = 0.0F;

  {
    const float* __restrict__ l = left_in.data();
    const float* __restrict__ r = right_in.data();
    float* __restrict__ d = data.data();

    for (size_t i = 0; i < n_samples; ++i) {
      const size_t idx = i * 2;

      d[idx] = l[i];
      d[idx + 1] = r[i];

      block_peak = std::max(block_peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
    }
  }

  ebur128_add_frames_float(ebur_state, data.data(), n_samples);

  auto failed = false;

  failed = (EBUR128_SUCCESS != ebur128_loudness_momentary(ebur_state, &momentary)) ||
           (EBUR128_SUCCESS != ebur128_loudness_shortterm(ebur_state, &shortterm)) ||
           (EBUR128_SUCCESS != ebur128_loudness_global(ebur_state, &global)) ||
           (EBUR128_SUCCESS != ebur128_relative_threshold(ebur_state, &relative)) ||
           (EBUR128_SUCCESS != ebur128_loudness_range(ebur_state, &range));

  const bool momentary_audible =
      !failed && std::isfinite(momentary) && (block_peak > 0.0F) && (momentary > settings->silenceThreshold());

  const bool history_reset =
      guard.advance(block_time, gap_seconds, momentary_audible, min_history, reset_after_silence);

  if (std::isinf(momentary) || std::isnan(momentary)) {
    /**
     * Assuming zero so that the output gain is negative.
     * This should avoid undesirably high amplification in case
     * a bad resutla comes from libebur128
     */

    momentary = 0.0;
  }

  if (shortterm > 10.0 || std::isinf(shortterm) || std::isnan(shortterm)) {
    /**
     * Sometimes when a stream is started right after Easy Effects has been
     * initialized a very large shorterm value is calculated.
     * Probably because of some weird high intensity transient. So it is better
     * to ignore unreasonable large values. When they happen we just set the
     * shorterm value to the momentary loudness.
     */

    shortterm = momentary;
  }

  if (global > 10.0 || std::isinf(global) || std::isnan(global)) {
    /**
     * Sometimes when a stream is started right after Easy Effects has been
     * initialized a very large integrated value is calculated.
     * Probably because of some weird high intensity transient. So it is better
     * to ignore unreasonable large values. When they happen we just set the
     * global value to the momentary loudness.
     */

    global = momentary;
  }

  if (history_reset) {
    clear_positive_gain();
    request_ebur128_reinit();

    if (!momentary_audible && settings->forceSilence()) {
      internal_output_gain = util::minimum_linear_d_level;
    }
  } else if (momentary > settings->silenceThreshold() && !failed) {
    double peak_L = 0.0;
    double peak_R = 0.0;

    if (EBUR128_SUCCESS != ebur128_prev_sample_peak(ebur_state, 0U, &peak_L)) {
      failed = true;
    }

    if (EBUR128_SUCCESS != ebur128_prev_sample_peak(ebur_state, 1U, &peak_R)) {
      failed = true;
    }

    if (!failed) {
      switch (settings->reference()) {
        case 0:  // momentary
          loudness = momentary;
          break;
        case 1:  // shortterm
          loudness = shortterm;
          break;
        case 2:  // integrated
          loudness = global;
          break;
        case 3:  // Geometric Mean (MSI)
          loudness = std::cbrt(momentary * shortterm * global);
          break;
        case 4: {  // Geometric Mean (MSI)
          loudness = std::sqrt(std::fabs(momentary * shortterm));

          if (momentary < 0 && shortterm < 0) {
            loudness *= -1;
          }

          break;
        }
        case 5: {  // Geometric Mean (MS)
          loudness = std::sqrt(std::fabs(momentary * global));

          if (momentary < 0 && global < 0) {
            loudness *= -1;
          }

          break;
        }
        case 6: {  // Geometric Mean (SI)
          loudness = std::sqrt(std::fabs(shortterm * global));

          if (shortterm < 0 && global < 0) {
            loudness *= -1;
          }

          break;
        }
        default:
          break;
      }

      const double diff = settings->target() - loudness;

      // 10^(diff/20). The way below should be faster than using pow
      const double gain = std::exp((diff / 20.0) * std::numbers::ln10);

      const double peak = (peak_L > peak_R) ? peak_L : peak_R;

      const auto db_peak = util::linear_to_db(peak);

      if (db_peak > util::minimum_db_level) {
        const double max_gain = 1.0 / peak;  // safe ceiling
        const double target_gain = std::min(gain, max_gain);

        // Smoothing the gain correction through a leaky integrator:
        // g[n]=α⋅g[n−1]+(1−α)⋅gtarget​[n]

        // choose based on whether gain is rising or falling
        double alpha = (target_gain < prev_gain) ? attack_coeff : release_coeff;

        internal_output_gain = (alpha * prev_gain) + ((1.0 - alpha) * target_gain);
        internal_output_gain = guard.limit(internal_output_gain, max_gain_db);

        prev_gain = internal_output_gain;
      }
    }
  } else if (settings->forceSilence()) {
    internal_output_gain = util::minimum_linear_d_level;
  }

  const double limited_gain = guard.limit(internal_output_gain, max_gain_db);
  internal_output_gain = limited_gain;

  std::ranges::copy(left_in, left_out.begin());
  std::ranges::copy(right_in, right_out.begin());

  const float final_gain = static_cast<float>(limited_gain) * output_gain;

  if (final_gain != 1.0F) {
    apply_gain(left_out, right_out, final_gain);
  }

  if (updateLevelMeters) {
    get_peaks(left_in, right_in, left_out, right_out);
  }
}

void Autogain::process([[maybe_unused]] std::span<float>& left_in,
                       [[maybe_unused]] std::span<float>& right_in,
                       [[maybe_unused]] std::span<float>& left_out,
                       [[maybe_unused]] std::span<float>& right_out,
                       [[maybe_unused]] std::span<float>& probe_left,
                       [[maybe_unused]] std::span<float>& probe_right) {}

auto Autogain::get_latency_seconds() -> float {
  return 0.0F;
}

float Autogain::getMomentaryLevel() const {
  return momentary;
}

float Autogain::getShorttermLevel() const {
  return shortterm;
}

float Autogain::getIntegratedLevel() const {
  return global;
}

float Autogain::getRelativeLevel() const {
  return relative;
}

float Autogain::getRangeLevel() const {
  return range;
}

float Autogain::getLoudnessLevel() const {
  return loudness;
}

float Autogain::getOutputGainLevel() const {
  return util::linear_to_db(internal_output_gain);
}

void Autogain::resetHistory() {
  std::scoped_lock<std::mutex> lock(data_mutex);

  internal_output_gain = 1.0;
  prev_gain = 1.0;
  last_process_time.reset();
  guard.reset();
  guard.sync_minimum(min_history_seconds.load(std::memory_order_relaxed));

  if (rate != 0U && n_samples != 0U) {
    request_ebur128_reinit();
  } else {
    ebur128_ready = false;
  }
}
