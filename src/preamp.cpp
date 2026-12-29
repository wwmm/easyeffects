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

#include "preamp.hpp"
#include <qnamespace.h>
#include <qobjectdefs.h>
#include <qtypes.h>
#include <QApplication>
#include <algorithm>
#include <format>
#include <span>
#include <string>
#include "db_manager.hpp"
#include "easyeffects_db_preamp.h"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"
#include "tags_plugin_name.hpp"
#include "util.hpp"

Preamp::Preamp(const std::string& tag, pw::Manager* pipe_manager, PipelineType pipe_type, QString instance_id)
    : PluginBase(tag,
                 tags::plugin_name::BaseName::preamp,
                 tags::plugin_package::Package::ee,
                 instance_id,
                 pipe_manager,
                 pipe_type),
      settings(db::Manager::self().get_plugin_db<DbPreamp>(pipe_type,
                                                           tags::plugin_name::BaseName::preamp + "#" + instance_id)) {
  bypass = settings->bypass();
  mute_left = settings->muteLeft();
  mute_right = settings->muteRight();
  split_channels = settings->splitChannels();

  left_gain = util::db_to_linear(settings->leftGain());
  right_gain = util::db_to_linear(settings->rightGain());

  connect(settings, &DbPreamp::bypassChanged, [&] { bypass = settings->bypass(); });
  connect(settings, &DbPreamp::muteLeftChanged, [&] { mute_left = settings->muteLeft(); });
  connect(settings, &DbPreamp::muteRightChanged, [&] { mute_right = settings->muteRight(); });
  connect(settings, &DbPreamp::splitChannelsChanged, [&] { split_channels = settings->splitChannels(); });

  connect(settings, &DbPreamp::leftGainChanged, [&] { left_gain = util::db_to_linear(settings->leftGain()); });
  connect(settings, &DbPreamp::rightGainChanged, [&] { right_gain = util::db_to_linear(settings->rightGain()); });
}

Preamp::~Preamp() {
  if (connected_to_pw) {
    disconnect_from_pw();
  }

  /**
   * Generally we do not reset settings on class destruction, but the PreAmp
   * is a special plugin that allows the user to set a big positive gain.
   * If the effect was set with a huge gain and afterwards it will be loaded in
   * a different pipeline, the resulting level could be disturbing and may
   * also damage speakers/ears.
   * In order to avoid these issues, we reset the settings to always load the
   * plugin at 0 db gain level.
   */
  Preamp::reset();

  settings->disconnect();

  util::debug(std::format("{}{} destroyed", log_tag, name.toStdString()));
}

void Preamp::reset() {
  settings->setDefaults();
}

void Preamp::clear_data() {}

void Preamp::setup() {}

void Preamp::process(std::span<float>& left_in,
                     std::span<float>& right_in,
                     std::span<float>& left_out,
                     std::span<float>& right_out) {
  std::ranges::copy(left_in, left_out.begin());
  std::ranges::copy(right_in, right_out.begin());

  if (bypass) {
    return;
  }

  const auto l_gain = mute_left ? 0.0F : left_gain;
  // NOLINTNEXTLINE(readability-avoid-nested-conditional-operator)
  const auto r_gain = split_channels ? (mute_right ? 0.0F : right_gain) : l_gain;

  if (l_gain != 1.0F || r_gain != 1.0F) {
    float* __restrict l_ptr = left_out.data();
    float* __restrict r_ptr = right_out.data();

    for (uint i = 0U; i < n_samples; i++) {
      l_ptr[i] *= l_gain;
      r_ptr[i] *= r_gain;
    }
  }

  if (updateLevelMeters) {
    get_peaks(left_in, right_in, left_out, right_out);
  }
}

void Preamp::process([[maybe_unused]] std::span<float>& left_in,
                     [[maybe_unused]] std::span<float>& right_in,
                     [[maybe_unused]] std::span<float>& left_out,
                     [[maybe_unused]] std::span<float>& right_out,
                     [[maybe_unused]] std::span<float>& probe_left,
                     [[maybe_unused]] std::span<float>& probe_right) {}

auto Preamp::get_latency_seconds() -> float {
  return 0.0F;
}
