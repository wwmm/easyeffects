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

#include "crossfeed.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <mutex>
#include <span>
#include <string>
#include <vector>
#include "db_manager.hpp"
#include "easyeffects_db_crossfeed.h"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"
#include "tags_plugin_name.hpp"
#include "util.hpp"

Crossfeed::Crossfeed(const std::string& tag, pw::Manager* pipe_manager, PipelineType pipe_type, QString instance_id)
    : PluginBase(tag,
                 tags::plugin_name::BaseName::crossfeed,
                 tags::plugin_package::Package::bs2b,
                 instance_id,
                 pipe_manager,
                 pipe_type),
      settings(
          db::Manager::self().get_plugin_db<DbCrossfeed>(pipe_type,
                                                         tags::plugin_name::BaseName::crossfeed + "#" + instance_id)) {
  // bypass, input and output gain controls

  init_common_controls<DbCrossfeed>(settings);

  // specific plugin controls

  set_fcut(settings->fcut());
  set_feed(settings->feed());

  connect(settings, &DbCrossfeed::fcutChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    set_fcut(settings->fcut());
  });

  connect(settings, &DbCrossfeed::feedChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    set_feed(settings->feed());
  });

  connect(settings, &DbCrossfeed::delayChanged, [&] {
    std::scoped_lock<std::mutex> lock(data_mutex);

    update_delay_samples();
  });
}

Crossfeed::~Crossfeed() {
  if (connected_to_pw) {
    disconnect_from_pw();
  }

  settings->disconnect();

  util::debug(std::format("{}{} destroyed", log_tag, name.toStdString()));
}

void Crossfeed::reset() {
  settings->setDefaults();
}

void Crossfeed::clear_data() {
  setup();
}

void Crossfeed::setup() {
  if (rate == 0 || n_samples == 0) {
    // Some signals may be emitted before PipeWire calls our setup function
    return;
  }

  std::scoped_lock<std::mutex> lock(data_mutex);

  data_left.resize(2U * static_cast<size_t>(n_samples));
  data_right.resize(2U * static_cast<size_t>(n_samples));

  if (rate != bs2b_left.get_srate()) {
    bs2b_left.set_srate(rate);
    bs2b_right.set_srate(rate);
  }

  allocate_delay_buffers();

  update_delay_samples();
}

void Crossfeed::set_fcut(const int value) {
  bs2b_left.set_level_fcut(value);
  bs2b_right.set_level_fcut(value);
}

void Crossfeed::set_feed(const double value) {
  // bs2b expects the feed level in tenths of a decibel
  const auto feed = static_cast<int>(std::lround(10.0 * value));

  bs2b_left.set_level_feed(feed);
  bs2b_right.set_level_feed(feed);
}

void Crossfeed::allocate_delay_buffers() {
  /*
   * The buffers are sized for the largest delay the database allows, so moving
   * the delay control never has to reallocate in the audio thread. Two extra
   * slots leave room for the current sample and the linear interpolation.
   */

  const auto max_delay = settings->getMaxValue("delay") * 1.0e-6 * static_cast<double>(rate);

  const auto size = static_cast<size_t>(std::ceil(max_delay)) + 2U;

  delay_buffer_left.assign(size, 0.0F);
  delay_buffer_right.assign(size, 0.0F);

  delay_write_index = 0U;
}

void Crossfeed::update_delay_samples() {
  if (delay_buffer_left.size() < 2U) {
    delay_samples = 0.0F;

    return;
  }

  const auto samples = settings->delay() * 1.0e-6 * static_cast<double>(rate);

  const auto max_samples = static_cast<double>(delay_buffer_left.size() - 2U);

  delay_samples = static_cast<float>(std::clamp(samples, 0.0, max_samples));
}

auto Crossfeed::read_delayed(const std::vector<float>& buffer) const -> float {
  // Fractional delay through linear interpolation between neighbouring samples.

  const auto size = buffer.size();

  const auto whole = static_cast<size_t>(delay_samples);

  const auto frac = delay_samples - static_cast<float>(whole);

  const auto newer = (delay_write_index + size - whole) % size;
  const auto older = (newer + size - 1U) % size;

  return ((1.0F - frac) * buffer[newer]) + (frac * buffer[older]);
}

void Crossfeed::process(std::span<float>& left_in,
                        std::span<float>& right_in,
                        std::span<float>& left_out,
                        std::span<float>& right_out) {
  std::scoped_lock<std::mutex> lock(data_mutex);

  if (bypass || delay_buffer_left.empty()) {
    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    return;
  }

  if (input_gain != 1.0F) {
    apply_gain(left_in, right_in, input_gain);
  }

  const auto count = left_in.size();

  for (size_t n = 0U; n < count; n++) {
    data_left[n * 2U] = left_in[n];
    data_left[(n * 2U) + 1U] = 0.0F;

    data_right[n * 2U] = 0.0F;
    data_right[(n * 2U) + 1U] = right_in[n];
  }

  bs2b_left.cross_feed(data_left.data(), static_cast<int>(count));
  bs2b_right.cross_feed(data_right.data(), static_cast<int>(count));

  const auto buffer_size = delay_buffer_left.size();

  for (size_t n = 0U; n < count; n++) {
    delay_buffer_left[delay_write_index] = data_left[(n * 2U) + 1U];  // left signal fed to the right ear
    delay_buffer_right[delay_write_index] = data_right[n * 2U];       // right signal fed to the left ear

    left_out[n] = data_left[n * 2U] + read_delayed(delay_buffer_right);
    right_out[n] = data_right[(n * 2U) + 1U] + read_delayed(delay_buffer_left);

    delay_write_index = (delay_write_index + 1U) % buffer_size;
  }

  if (output_gain != 1.0F) {
    apply_gain(left_out, right_out, output_gain);
  }

  if (updateLevelMeters) {
    get_peaks(left_in, right_in, left_out, right_out);
  }
}

void Crossfeed::process([[maybe_unused]] std::span<float>& left_in,
                        [[maybe_unused]] std::span<float>& right_in,
                        [[maybe_unused]] std::span<float>& left_out,
                        [[maybe_unused]] std::span<float>& right_out,
                        [[maybe_unused]] std::span<float>& probe_left,
                        [[maybe_unused]] std::span<float>& probe_right) {}

auto Crossfeed::get_latency_seconds() -> float {
  return 0.0F;
}
