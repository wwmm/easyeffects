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

#include "multiband_limiter.hpp"
#include <qlist.h>
#include <qnamespace.h>
#include <qobjectdefs.h>
#include <qtypes.h>
#include <spa/utils/defs.h>
#include <QApplication>
#include <QString>
#include <algorithm>
#include <format>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include "db_manager.hpp"
#include "easyeffects_db_multiband_limiter.h"
#include "lv2_macros.hpp"
#include "lv2_wrapper.hpp"
#include "multi_band_macros.hpp"
#include "pipeline_type.hpp"
#include "plugin_base.hpp"
#include "pw_manager.hpp"
#include "tags_multiband_limiter.hpp"
#include "tags_plugin_name.hpp"
#include "util.hpp"

MultibandLimiter::MultibandLimiter(const std::string& tag,
                                   pw::Manager* pipe_manager,
                                   PipelineType pipe_type,
                                   QString instance_id)
    : PluginBase(tag,
                 tags::plugin_name::BaseName::multibandLimiter,
                 tags::plugin_package::Package::lsp,
                 instance_id,
                 pipe_manager,
                 pipe_type,
                 true),
      settings(db::Manager::self().get_plugin_db<DbMultibandLimiter>(
          pipe_type,
          tags::plugin_name::BaseName::multibandLimiter + "#" + instance_id)),
      frequency_range_end(n_bands),
      band_input_gain(n_bands),
      band_reduction_left(n_bands),
      band_reduction_right(n_bands) {
  constexpr auto lv2_plugin_uri = "http://lsp-plug.in/plugins/lv2/sc_mb_limiter_stereo";

  lv2_wrapper = std::make_unique<lv2::Lv2Wrapper>(lv2_plugin_uri);

  packageInstalled = lv2_wrapper->found_plugin;

  if (!packageInstalled) {
    util::debug(std::format("{}{} is not installed", log_tag, lv2_plugin_uri));
  }

  init_common_controls<DbMultibandLimiter>(settings);

  // specific plugin controls

  connect(settings, &DbMultibandLimiter::sidechainSourceChanged, [&] { update_sidechain_links(); });
  connect(settings, &DbMultibandLimiter::sidechainInputDeviceChanged, [&] { update_sidechain_links(); });

  BIND_LV2_PORT("on", outputLimiter, setOutputLimiter, DbMultibandLimiter::outputLimiterChanged);
  BIND_LV2_PORT("mode", operatingMode, setOperatingMode, DbMultibandLimiter::operatingModeChanged);
  BIND_LV2_PORT("lm", limiterMode, setLimiterMode, DbMultibandLimiter::limiterModeChanged);
  BIND_LV2_PORT("lk", lookahead, setLookahead, DbMultibandLimiter::lookaheadChanged);
  BIND_LV2_PORT("ovs", oversampling, setOversampling, DbMultibandLimiter::oversamplingChanged);
  BIND_LV2_PORT("dither", dithering, setDithering, DbMultibandLimiter::ditheringChanged);
  BIND_LV2_PORT("envb", envelopeBoost, setEnvelopeBoost, DbMultibandLimiter::envelopeBoostChanged);
  BIND_LV2_PORT("extsc", sidechainSource, setSidechainSource, DbMultibandLimiter::sidechainSourceChanged);
  BIND_LV2_PORT("at", attack, setAttack, DbMultibandLimiter::attackChanged);
  BIND_LV2_PORT("rt", release, setRelease, DbMultibandLimiter::releaseChanged);
  BIND_LV2_PORT("gb", gainBoost, setGainBoost, DbMultibandLimiter::gainBoostChanged);
  BIND_LV2_PORT("slink", stereoLink, setStereoLink, DbMultibandLimiter::stereoLinkChanged);
  BIND_LV2_PORT_DB("th", threshold, setThreshold, DbMultibandLimiter::thresholdChanged, false);

  // ALR controls
  BIND_LV2_PORT("alr", alr, setAlr, DbMultibandLimiter::alrChanged);
  BIND_LV2_PORT("aat", alrAttack, setAlrAttack, DbMultibandLimiter::alrAttackChanged);
  BIND_LV2_PORT("art", alrRelease, setAlrRelease, DbMultibandLimiter::alrReleaseChanged);
  BIND_LV2_PORT("asm", alrKneeSmooth, setAlrKneeSmooth, DbMultibandLimiter::alrKneeSmoothChanged);
  BIND_LV2_PORT_DB("akn", alrKnee, setAlrKnee, DbMultibandLimiter::alrKneeChanged, false);

  // dB controls with -inf mode.
  BIND_LV2_PORT_DB("in2lk", inputToLink, setInputToLink, DbMultibandLimiter::inputToLinkChanged, true);
  BIND_LV2_PORT_DB("in2sc", inputToSidechain, setInputToSidechain, DbMultibandLimiter::inputToSidechainChanged, true);
  BIND_LV2_PORT_DB("sc2in", sidechainToInput, setSidechainToInput, DbMultibandLimiter::sidechainToInputChanged, true);
  BIND_LV2_PORT_DB("sc2lk", sidechainToLink, setSidechainToLink, DbMultibandLimiter::sidechainToLinkChanged, true);
  BIND_LV2_PORT_DB("lk2sc", linkToSidechain, setLinkToSidechain, DbMultibandLimiter::linkToSidechainChanged, true);
  BIND_LV2_PORT_DB("lk2in", linkToInput, setLinkToInput, DbMultibandLimiter::linkToInputChanged, true);

  bind_bands();
}

MultibandLimiter::~MultibandLimiter() {
  stop_worker();

  if (connected_to_pw) {
    disconnect_from_pw();
  }

  settings->disconnect();

  util::debug(std::format("{}{} destroyed", log_tag, name.toStdString()));
}

void MultibandLimiter::reset() {
  settings->setDefaults();
}

void MultibandLimiter::clear_data() {
  if (lv2_wrapper == nullptr) {
    return;
  }

  {
    std::scoped_lock<std::mutex> lock(data_mutex);

    lv2_wrapper->destroy_instance_locked();
  }

  setup();
}

// NOLINTNEXTLINE(readability-function-size,hicpp-function-size)
void MultibandLimiter::bind_bands() {
  using namespace tags::multiband_limiter;

  BIND_LV2_PORT(se[1].data(), band1Enable, setBand1Enable, DbMultibandLimiter::band1EnableChanged);
  BIND_LV2_PORT(se[2].data(), band2Enable, setBand2Enable, DbMultibandLimiter::band2EnableChanged);
  BIND_LV2_PORT(se[3].data(), band3Enable, setBand3Enable, DbMultibandLimiter::band3EnableChanged);
  BIND_LV2_PORT(se[4].data(), band4Enable, setBand4Enable, DbMultibandLimiter::band4EnableChanged);
  BIND_LV2_PORT(se[5].data(), band5Enable, setBand5Enable, DbMultibandLimiter::band5EnableChanged);
  BIND_LV2_PORT(se[6].data(), band6Enable, setBand6Enable, DbMultibandLimiter::band6EnableChanged);
  BIND_LV2_PORT(se[7].data(), band7Enable, setBand7Enable, DbMultibandLimiter::band7EnableChanged);

  BIND_LV2_PORT(sf[1].data(), band1SplitFrequency, setBand1SplitFrequency,
                DbMultibandLimiter::band1SplitFrequencyChanged);
  BIND_LV2_PORT(sf[2].data(), band2SplitFrequency, setBand2SplitFrequency,
                DbMultibandLimiter::band2SplitFrequencyChanged);
  BIND_LV2_PORT(sf[3].data(), band3SplitFrequency, setBand3SplitFrequency,
                DbMultibandLimiter::band3SplitFrequencyChanged);
  BIND_LV2_PORT(sf[4].data(), band4SplitFrequency, setBand4SplitFrequency,
                DbMultibandLimiter::band4SplitFrequencyChanged);
  BIND_LV2_PORT(sf[5].data(), band5SplitFrequency, setBand5SplitFrequency,
                DbMultibandLimiter::band5SplitFrequencyChanged);
  BIND_LV2_PORT(sf[6].data(), band6SplitFrequency, setBand6SplitFrequency,
                DbMultibandLimiter::band6SplitFrequencyChanged);
  BIND_LV2_PORT(sf[7].data(), band7SplitFrequency, setBand7SplitFrequency,
                DbMultibandLimiter::band7SplitFrequencyChanged);

  BIND_BANDS_PROPERTY(on, LimiterEnable, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(bs, Solo, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(bm, Mute, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(lm, LimiterMode, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(gb, GainBoost, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(at, Attack, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(rt, Release, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(bsl, StereoLink, DbMultibandLimiter);
  BIND_BANDS_PROPERTY_DB(th, Threshold, DbMultibandLimiter, false);
  BIND_BANDS_PROPERTY_DB(bmk, Makeup, DbMultibandLimiter, false);

  // ALR controls
  BIND_BANDS_PROPERTY(alr, Alr, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(aat, AlrAttack, DbMultibandLimiter);
  BIND_BANDS_PROPERTY(aksm, AlrKneeSmooth, DbMultibandLimiter);
  BIND_BANDS_PROPERTY_DB(art, AlrRelease, DbMultibandLimiter, false);
  BIND_BANDS_PROPERTY_DB(akn, AlrKnee, DbMultibandLimiter, false);

  // dB controls with -inf mode.
  BIND_BANDS_PROPERTY_DB(bpa, Preamp, DbMultibandLimiter, true);
}

void MultibandLimiter::setup() {
  if (rate == 0 || n_samples == 0) {
    // Some signals may be emitted before PipeWire calls our setup function
    return;
  }

  std::scoped_lock<std::mutex> lock(data_mutex);

  if (!lv2_wrapper->found_plugin) {
    return;
  }

  lv2_wrapper->set_n_samples(n_samples);

  if (lv2_wrapper->has_instance() && rate == lv2_wrapper->get_rate()) {
    return;
  }

  ready = false;

  // NOLINTBEGIN(clang-analyzer-cplusplus.NewDeleteLeaks)
  QMetaObject::invokeMethod(
      baseWorker,
      [this] {
        lv2_wrapper->create_instance(rate);

        std::scoped_lock<std::mutex> lock(data_mutex);

        ready = true;
      },
      Qt::QueuedConnection);
  // NOLINTEND(clang-analyzer-cplusplus.NewDeleteLeaks)
}

void MultibandLimiter::process([[maybe_unused]] std::span<float>& left_in,
                               [[maybe_unused]] std::span<float>& right_in,
                               [[maybe_unused]] std::span<float>& left_out,
                               [[maybe_unused]] std::span<float>& right_out) {}

void MultibandLimiter::process(std::span<float>& left_in,
                               std::span<float>& right_in,
                               std::span<float>& left_out,
                               std::span<float>& right_out,
                               std::span<float>& probe_left,
                               std::span<float>& probe_right) {
  std::scoped_lock<std::mutex> lock(data_mutex);

  if (bypass) {
    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    return;
  }

  if (!ready) {
    std::ranges::copy(left_in, left_out.begin());
    std::ranges::copy(right_in, right_out.begin());

    if (output_gain != 1.0F) {
      apply_gain(left_out, right_out, output_gain);
    }

    return;
  }

  if (input_gain != 1.0F) {
    apply_gain(left_in, right_in, input_gain);
  }

  lv2_wrapper->connect_data_ports(left_in, right_in, left_out, right_out, probe_left, probe_right);
  lv2_wrapper->run();

  if (output_gain != 1.0F) {
    apply_gain(left_out, right_out, output_gain);
  }

  // This plugin gives the latency in number of samples

  const auto lv = static_cast<uint>(lv2_wrapper->get_control_port_value("out_latency"));

  if (latency_n_frames != lv) {
    latency_n_frames = lv;

    latency_value = static_cast<float>(latency_n_frames) / static_cast<float>(rate);

    util::debug(std::format("{}{} latency: {} s", log_tag, name.toStdString(), latency_value));

    update_filter_params();
  }

  if (updateLevelMeters) {
    get_peaks(left_in, right_in, left_out, right_out);

    main_reduction_l_port_value = util::linear_to_db(lv2_wrapper->get_control_port_value("rlm_l"));
    main_reduction_r_port_value = util::linear_to_db(lv2_wrapper->get_control_port_value("rlm_r"));

    for (uint n = 0U; n < n_bands; n++) {
      // Unlike other LSP multiband plugins, this one has port indexes for
      // bands starting from 1.
      const auto nstr = util::to_string(n + 1);

      frequency_range_end[n] = lv2_wrapper->get_control_port_value("bfe_" + nstr);

      band_input_gain[n] = util::linear_to_db(lv2_wrapper->get_control_port_value("ig_" + nstr));

      band_reduction_left[n] = util::linear_to_db(lv2_wrapper->get_control_port_value("rlm_" + nstr + "l"));
      band_reduction_right[n] = util::linear_to_db(lv2_wrapper->get_control_port_value("rlm_" + nstr + "r"));
    }
  }
}

void MultibandLimiter::update_sidechain_links() {
  if (settings->defaultSidechainSourceLabelsValue()[settings->sidechainSource()] != "External") {
    pm->destroy_links(list_proxies);

    list_proxies.clear();

    return;
  }

  const auto device_name = settings->sidechainInputDevice();

  auto input_device = pm->model_nodes.get_node_by_name(device_name);

  input_device = input_device.serial == SPA_ID_INVALID ? pm->ee_source_node : input_device;

  pm->destroy_links(list_proxies);

  list_proxies.clear();

  for (const auto& link : pm->link_nodes(input_device.id, get_node_id(), true)) {
    list_proxies.push_back(link);
  }
}

void MultibandLimiter::update_probe_links() {
  update_sidechain_links();
}

auto MultibandLimiter::get_latency_seconds() -> float {
  return this->latency_value;
}

float MultibandLimiter::getMainReductionLeft() const {
  return this->main_reduction_l_port_value;
}

float MultibandLimiter::getMainReductionRight() const {
  return this->main_reduction_r_port_value;
}

QList<double> MultibandLimiter::getFrequencyRangeEnd() const {
  return frequency_range_end;
}

QList<double> MultibandLimiter::getBandInputGain() const {
  return band_input_gain;
}

QList<double> MultibandLimiter::getBandReductionLeft() const {
  return band_reduction_left;
}

QList<double> MultibandLimiter::getBandReductionRight() const {
  return band_reduction_right;
}
