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

namespace {

auto combine_reference_loudness(int reference,
                                double momentary,
                                double shortterm,
                                double global,
                                double current_loudness) -> double {
  switch (reference) {
    case 0:  // momentary
      return momentary;
    case 1:  // shortterm
      return shortterm;
    case 2:  // integrated
      return global;
    case 3:  // Geometric Mean (MSI)
      return std::cbrt(momentary * shortterm * global);
    case 4: {  // Geometric Mean (MS)
      double result = std::sqrt(std::fabs(momentary * shortterm));

      if (momentary < 0 && shortterm < 0) {
        result *= -1;
      }

      return result;
    }
    case 5: {  // Geometric Mean (MI)
      double result = std::sqrt(std::fabs(momentary * global));

      if (momentary < 0 && global < 0) {
        result *= -1;
      }

      return result;
    }
    case 6: {  // Geometric Mean (SI)
      double result = std::sqrt(std::fabs(shortterm * global));

      if (shortterm < 0 && global < 0) {
        result *= -1;
      }

      return result;
    }
    default:
      return current_loudness;
  }
}

}  // namespace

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
  apply_guard_limits();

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

  connect(settings, &DbAutogain::enableMaximumGainChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    max_gain_enabled.store(settings->enableMaximumGain(), std::memory_order_release);
    apply_guard_limits();
  });

  connect(settings, &DbAutogain::maximumGainChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    max_gain_db_limit.store(settings->maximumGain(), std::memory_order_release);
    apply_guard_limits();
  });

  connect(settings, &DbAutogain::resetAfterSilenceChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    const auto reset_seconds = static_cast<double>(settings->resetAfterSilence());
    reset_after_silence_seconds.store(reset_seconds, std::memory_order_release);

    if (reset_seconds <= 0.0) {
      last_process_time.reset();
      last_block_time = 0.0;
      silence_elapsed_seconds = 0.0;
      partial_window_correction_armed = false;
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
    last_block_time = 0.0;
    silence_elapsed_seconds = 0.0;
    partial_window_correction_armed = false;
  }
}

void Autogain::clear_data() {
  std::scoped_lock<std::mutex> lock(data_mutex);

  if (configured_rate == 0U || configured_n_samples == 0U) {
    return;
  }

  if (ebur128_ready && configured_rate == old_rate) {
    return;
  }

  guard.reset();

  if (reset_after_silence_seconds.load(std::memory_order_relaxed) > 0.0) {
    clear_positive_gain();
  }

  apply_guard_limits();

  if (ebur_measured_frames > 0U) {
    partial_window_correction_armed = false;
  }

  request_ebur128_reinit_locked(configured_rate, configured_n_samples);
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

    const uint64_t packed_format = pending_format.load(std::memory_order_acquire);
    const auto req_rate = static_cast<uint>(packed_format >> 32U);
    const auto req_n_samples = static_cast<uint>(packed_format & 0xffffffffULL);
    const int req_max_history = max_history_seconds.load(std::memory_order_acquire);

    if (reinit_state.load(std::memory_order_acquire) != current_state) {
      observed_state = current_state;
      continue;
    }

    ebur128_state* new_state = create_ebur128(req_rate, req_n_samples, req_max_history);
    ebur128_state* old_state = nullptr;

    {
      std::scoped_lock<std::mutex> lock(data_mutex);

      if (reinit_state.load(std::memory_order_acquire) == current_state && req_rate == configured_rate &&
          req_n_samples == configured_n_samples && new_state != nullptr) {
        old_state = ebur_state;
        ebur_state = new_state;
        new_state = nullptr;
        old_rate = req_rate;
        ebur_measured_frames = 0U;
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

void Autogain::request_ebur128_reinit_locked(uint target_rate, uint target_n_samples) {
  ebur128_ready = false;
  ebur_measured_frames = 0U;

  const uint64_t packed_format = (static_cast<uint64_t>(static_cast<uint32_t>(target_rate)) << 32U) |
                                 static_cast<uint64_t>(static_cast<uint32_t>(target_n_samples));
  pending_format.store(packed_format, std::memory_order_release);
  reinit_state.fetch_add(k_reinit_epoch_step, std::memory_order_acq_rel);
  reinit_state.notify_one();
}

void Autogain::sync_guard_settings() {
  max_history_seconds.store(settings->maximumHistory(), std::memory_order_release);
  min_history_seconds.store(static_cast<double>(settings->minimumHistory()), std::memory_order_release);
  max_gain_enabled.store(settings->enableMaximumGain(), std::memory_order_release);
  max_gain_db_limit.store(settings->maximumGain(), std::memory_order_release);
  reset_after_silence_seconds.store(static_cast<double>(settings->resetAfterSilence()), std::memory_order_release);
}

void Autogain::apply_guard_limits() {
  guard.sync_minimum(min_history_seconds.load(std::memory_order_relaxed));

  const bool ceiling_enabled = max_gain_enabled.load(std::memory_order_relaxed);
  const double max_gain_db = max_gain_db_limit.load(std::memory_order_relaxed);

  internal_output_gain = guard.limit(internal_output_gain, ceiling_enabled, max_gain_db);
  prev_gain = guard.limit(prev_gain, ceiling_enabled, max_gain_db);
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
  const uint target_rate = rate;
  const uint target_n_samples = n_samples;

  if (target_rate == 0U || target_n_samples == 0U) {
    // Some signals may be emitted before PipeWire calls our setup function
    return;
  }

  std::scoped_lock<std::mutex> lock(data_mutex);

  configured_rate = target_rate;
  configured_n_samples = target_n_samples;

  block_time = static_cast<double>(target_n_samples) / static_cast<double>(target_rate);

  attack_coeff = std::exp(-block_time / attack_time);
  release_coeff = std::exp(-block_time / release_time);

  if (2U * static_cast<size_t>(target_n_samples) != data.size()) {
    data.resize(static_cast<size_t>(target_n_samples) * 2U);
  }

  // There is no need to reset libebur128 when n_samples change.
  // Only rate changes matter for it.

  if (ebur128_ready && target_rate == old_rate) {
    return;
  }

  guard.reset();

  if (reset_after_silence_seconds.load(std::memory_order_relaxed) > 0.0) {
    clear_positive_gain();
  }

  apply_guard_limits();

  if (ebur_measured_frames > 0U) {
    partial_window_correction_armed = false;
  }

  request_ebur128_reinit_locked(target_rate, target_n_samples);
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
  const bool ceiling_enabled = max_gain_enabled.load(std::memory_order_relaxed);
  const double max_gain_db = max_gain_db_limit.load(std::memory_order_relaxed);
  const double reset_after_silence = reset_after_silence_seconds.load(std::memory_order_relaxed);

  double gap_seconds = 0.0;

  if (reset_after_silence > 0.0) {
    const auto now = std::chrono::steady_clock::now();

    if (last_process_time.has_value() && last_block_time > 0.0) {
      const double elapsed = std::chrono::duration<double>(now - *last_process_time).count();
      const double raw_gap = std::max(0.0, elapsed - last_block_time);
      const double missing_quantum = (block_time > 0.0) ? std::min(last_block_time, block_time) : last_block_time;
      const bool meets_remaining_deadline = has_audible_history && (raw_gap > 0.0) &&
                                            (silence_elapsed_seconds + raw_gap + k_gap_epsilon >= reset_after_silence);

      if (meets_remaining_deadline || (raw_gap + k_gap_epsilon >= missing_quantum)) {
        gap_seconds = raw_gap;
      }
    }

    last_process_time = now;
    last_block_time = block_time;
  } else {
    last_process_time.reset();
    last_block_time = 0.0;
  }

  bool qualifying_gap_reset = false;

  if (reset_after_silence > 0.0) {
    if (has_audible_history && gap_seconds > 0.0) {
      silence_elapsed_seconds += gap_seconds;

      if (silence_elapsed_seconds + k_gap_epsilon >= reset_after_silence) {
        qualifying_gap_reset = true;
        has_audible_history = false;
        silence_elapsed_seconds = 0.0;
      }
    }
  } else {
    silence_elapsed_seconds = 0.0;
    partial_window_correction_armed = false;
  }

  if (!ebur128_ready) {
    bool qualifying_pending_silence_reset = false;

    if (reset_after_silence > 0.0 && has_audible_history) {
      const auto sample_count = std::min<size_t>({static_cast<size_t>(n_samples), left_in.size(), right_in.size()});
      bool definite_stereo_zero = (block_time > 0.0) && (sample_count > 0U);

      if (definite_stereo_zero) {
        const float* __restrict__ l = left_in.data();
        const float* __restrict__ r = right_in.data();

        for (size_t i = 0; i < sample_count; ++i) {
          if (l[i] != 0.0F || r[i] != 0.0F) {
            definite_stereo_zero = false;
            break;
          }
        }
      }

      if (definite_stereo_zero) {
        silence_elapsed_seconds += block_time;

        if (silence_elapsed_seconds + k_gap_epsilon >= reset_after_silence) {
          qualifying_pending_silence_reset = true;
          has_audible_history = false;
          silence_elapsed_seconds = 0.0;
        }
      } else if (sample_count > 0U) {
        silence_elapsed_seconds = 0.0;
      }
    }

    if (qualifying_gap_reset || qualifying_pending_silence_reset) {
      guard.reset();
      clear_positive_gain();
      partial_window_correction_armed = true;
    }

    guard.sync_minimum(min_history);

    const double limited_gain = guard.limit(internal_output_gain, ceiling_enabled, max_gain_db);
    internal_output_gain = limited_gain;
    prev_gain = guard.limit(prev_gain, ceiling_enabled, max_gain_db);

    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    const float final_gain = static_cast<float>(limited_gain) * output_gain;

    if (final_gain != 1.0F) {
      apply_gain(left_out, right_out, final_gain);
    }

    return;
  }

  if (guard.advance_gap(gap_seconds, reset_after_silence)) {
    guard.sync_minimum(min_history);
    clear_positive_gain();
    partial_window_correction_armed = true;

    const double limited_gain = guard.limit(internal_output_gain, ceiling_enabled, max_gain_db);
    internal_output_gain = limited_gain;
    prev_gain = guard.limit(prev_gain, ceiling_enabled, max_gain_db);

    if (configured_rate != 0U && configured_n_samples != 0U) {
      request_ebur128_reinit_locked(configured_rate, configured_n_samples);
    } else {
      ebur128_ready = false;
    }

    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    const float final_gain = static_cast<float>(limited_gain) * output_gain;

    if (final_gain != 1.0F) {
      apply_gain(left_out, right_out, final_gain);
    }

    if (updateLevelMeters) {
      get_peaks(left_in, right_in, left_out, right_out);
    }

    return;
  }

  if (qualifying_gap_reset) {
    clear_positive_gain();
    partial_window_correction_armed = true;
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

      const float frame_peak = std::max(std::fabs(l[i]), std::fabs(r[i]));
      block_peak = std::max(block_peak, frame_peak);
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

  const uint64_t max_window_frames =
      (configured_rate > 0U)
          ? static_cast<uint64_t>(std::ceil(static_cast<double>(configured_rate) * k_ebur128_shortterm_window))
          : 0U;

  if ((ebur_measured_frames > 0U || momentary_audible) && configured_rate > 0U) {
    ebur_measured_frames = std::min(ebur_measured_frames + static_cast<uint64_t>(n_samples), max_window_frames);
  }

  if (partial_window_correction_armed && max_window_frames > 0U && ebur_measured_frames >= max_window_frames) {
    partial_window_correction_armed = false;
  }

  const bool momentary_nonfinite = std::isinf(momentary) || std::isnan(momentary);
  const bool shortterm_fallback = (shortterm > 10.0) || std::isinf(shortterm) || std::isnan(shortterm);
  const bool global_fallback = (global > 10.0) || std::isinf(global) || std::isnan(global);

  const bool history_reset = guard.advance(block_time, 0.0, momentary_audible, min_history, reset_after_silence);

  bool qualifying_silence_reset = history_reset;

  if (momentary_audible) {
    silence_elapsed_seconds = 0.0;
    has_audible_history = true;
  } else if (has_audible_history && reset_after_silence > 0.0) {
    silence_elapsed_seconds += block_time;

    if (silence_elapsed_seconds + k_gap_epsilon >= reset_after_silence) {
      has_audible_history = false;
      silence_elapsed_seconds = 0.0;
      qualifying_silence_reset = true;
    }
  }

  if (history_reset) {
    has_audible_history = false;
    silence_elapsed_seconds = 0.0;
  }

  if (momentary_nonfinite) {
    /**
     * Assuming zero so that the output gain is negative.
     * This should avoid undesirably high amplification in case
     * a bad resutla comes from libebur128
     */

    momentary = 0.0;
  }

  if (shortterm_fallback) {
    /**
     * Sometimes when a stream is started right after Easy Effects has been
     * initialized a very large shorterm value is calculated.
     * Probably because of some weird high intensity transient. So it is better
     * to ignore unreasonable large values. When they happen we just set the
     * shorterm value to the momentary loudness.
     */

    shortterm = momentary;
  }

  if (global_fallback) {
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
    prev_gain = guard.limit(prev_gain, ceiling_enabled, max_gain_db);
    partial_window_correction_armed = true;

    if (configured_rate != 0U && configured_n_samples != 0U) {
      request_ebur128_reinit_locked(configured_rate, configured_n_samples);
    } else {
      ebur128_ready = false;
    }

    if (!momentary_audible && settings->forceSilence()) {
      internal_output_gain = util::minimum_linear_d_level;
    }
  } else {
    if (qualifying_silence_reset) {
      clear_positive_gain();
      prev_gain = guard.limit(prev_gain, ceiling_enabled, max_gain_db);
      partial_window_correction_armed = true;
    }

    if (momentary > settings->silenceThreshold() && !failed) {
      double peak_L = 0.0;
      double peak_R = 0.0;

      if (EBUR128_SUCCESS != ebur128_prev_sample_peak(ebur_state, 0U, &peak_L)) {
        failed = true;
      }

      if (EBUR128_SUCCESS != ebur128_prev_sample_peak(ebur_state, 1U, &peak_R)) {
        failed = true;
      }

      if (!failed) {
        const int reference = settings->reference();

        loudness = combine_reference_loudness(reference, momentary, shortterm, global, loudness);

        double gain_loudness = loudness;

        if (partial_window_correction_armed && configured_rate > 0U && ebur_measured_frames > 0U &&
            ebur_measured_frames < max_window_frames) {
          const double measured_seconds =
              static_cast<double>(ebur_measured_frames) / static_cast<double>(configured_rate);

          double corrected_momentary = momentary;

          if (!momentary_nonfinite && measured_seconds < k_ebur128_momentary_window) {
            corrected_momentary += 10.0 * std::log10(k_ebur128_momentary_window / measured_seconds);
          }

          double corrected_shortterm = shortterm;

          if (shortterm_fallback) {
            corrected_shortterm = corrected_momentary;
          } else {
            corrected_shortterm += 10.0 * std::log10(k_ebur128_shortterm_window / measured_seconds);
          }

          const double corrected_global = global_fallback ? corrected_momentary : global;

          gain_loudness = combine_reference_loudness(reference, corrected_momentary, corrected_shortterm,
                                                     corrected_global, loudness);
        }

        const double diff = settings->target() - gain_loudness;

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
          internal_output_gain = guard.limit(internal_output_gain, ceiling_enabled, max_gain_db);

          prev_gain = internal_output_gain;
        }
      }
    } else if (settings->forceSilence()) {
      internal_output_gain = util::minimum_linear_d_level;
    }
  }

  const double limited_gain = guard.limit(internal_output_gain, ceiling_enabled, max_gain_db);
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
  last_process_time.reset();
  last_block_time = 0.0;
  has_audible_history = false;
  silence_elapsed_seconds = 0.0;
  partial_window_correction_armed = false;
  guard.reset();

  if (reset_after_silence_seconds.load(std::memory_order_relaxed) > 0.0) {
    clear_positive_gain();
  }

  apply_guard_limits();

  if (configured_rate != 0U && configured_n_samples != 0U) {
    request_ebur128_reinit_locked(configured_rate, configured_n_samples);
  } else {
    ebur128_ready = false;
  }
}
