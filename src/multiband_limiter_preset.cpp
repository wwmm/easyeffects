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

#include "multiband_limiter_preset.hpp"
#include <qtypes.h>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include "easyeffects_db_multiband_limiter.h"
#include "pipeline_type.hpp"
#include "plugin_preset_base.hpp"
#include "presets_macros.hpp"
#include "tags_multiband_limiter.hpp"
#include "util.hpp"

MultibandLimiterPreset::MultibandLimiterPreset(PipelineType pipeline_type, const std::string& instance_name)
    : PluginPresetBase(pipeline_type, instance_name) {
  settings = get_db_instance<DbMultibandLimiter>(pipeline_type);
}

void MultibandLimiterPreset::save(nlohmann::json& json) {
  using namespace tags::multiband_limiter;

  json[section][instance_name]["bypass"] = settings->bypass();

  json[section][instance_name]["input-gain"] = settings->inputGain();

  json[section][instance_name]["output-gain"] = settings->outputGain();

  json[section][instance_name]["output-limiter"] = settings->outputLimiter();

  json[section][instance_name]["lookahead"] = settings->lookahead();

  json[section][instance_name]["oversampling"] = settings->oversampling();

  json[section][instance_name]["attack"] = settings->attack();

  json[section][instance_name]["release"] = settings->release();

  json[section][instance_name]["threshold"] = settings->threshold();

  json[section][instance_name]["gain-boost"] = settings->gainBoost();

  json[section][instance_name]["stereo-link"] = settings->stereoLink();

  json[section][instance_name]["alr"] = settings->alr();

  json[section][instance_name]["alr-attack"] = settings->alrAttack();

  json[section][instance_name]["alr-release"] = settings->alrRelease();

  json[section][instance_name]["alr-knee"] = settings->alrKnee();

  json[section][instance_name]["alr-knee-smooth"] = settings->alrKneeSmooth();

  json[section][instance_name]["input-to-sidechain"] = settings->inputToSidechain();

  json[section][instance_name]["input-to-link"] = settings->inputToLink();

  json[section][instance_name]["sidechain-to-input"] = settings->sidechainToInput();

  json[section][instance_name]["sidechain-to-link"] = settings->sidechainToLink();

  json[section][instance_name]["link-to-input"] = settings->linkToInput();

  json[section][instance_name]["link-to-sidechain"] = settings->linkToSidechain();

  json[section][instance_name]["operating-mode"] =
      settings->defaultOperatingModeLabelsValue()[settings->operatingMode()].toStdString();

  json[section][instance_name]["limiter-mode"] =
      settings->defaultLimiterModeLabelsValue()[settings->limiterMode()].toStdString();

  json[section][instance_name]["dithering"] =
      settings->defaultDitheringLabelsValue()[settings->dithering()].toStdString();

  json[section][instance_name]["envelope-boost"] =
      settings->defaultEnvelopeBoostLabelsValue()[settings->envelopeBoost()].toStdString();

  json[section][instance_name]["sidechain-source"] =
      settings->defaultSidechainSourceLabelsValue()[settings->sidechainSource()].toStdString();

  for (uint n = 0U; n < tags::multiband_limiter::n_bands; n++) {
    const auto nstr = util::to_string(n);
    const auto bandn = "band" + nstr;

    if (n > 0U) {
      json[section][instance_name][bandn]["enable-band"] = settings->property(band_enable[n].data()).value<bool>();

      json[section][instance_name][bandn]["split-frequency"] =
          settings->property(band_split_frequency[n].data()).value<double>();
    }

    json[section][instance_name][bandn]["limiter-enable"] =
        settings->property(band_limiter_enable[n].data()).value<bool>();

    json[section][instance_name][bandn]["solo"] = settings->property(band_solo[n].data()).value<bool>();

    json[section][instance_name][bandn]["mute"] = settings->property(band_mute[n].data()).value<bool>();

    json[section][instance_name][bandn]["gain-boost"] = settings->property(band_gain_boost[n].data()).value<bool>();

    json[section][instance_name][bandn]["attack"] = settings->property(band_attack[n].data()).value<double>();

    json[section][instance_name][bandn]["release"] = settings->property(band_release[n].data()).value<double>();

    json[section][instance_name][bandn]["stereo-link"] = settings->property(band_stereo_link[n].data()).value<double>();

    json[section][instance_name][bandn]["threshold"] = settings->property(band_threshold[n].data()).value<double>();

    json[section][instance_name][bandn]["makeup"] = settings->property(band_makeup[n].data()).value<double>();

    json[section][instance_name][bandn]["sidechain-preamp"] =
        settings->property(band_sidechain_preamp[n].data()).value<double>();

    json[section][instance_name][bandn]["alr"] = settings->property(band_alr[n].data()).value<bool>();

    json[section][instance_name][bandn]["alr-attack"] = settings->property(band_alr_attack[n].data()).value<double>();

    json[section][instance_name][bandn]["alr-release"] = settings->property(band_alr_release[n].data()).value<double>();

    json[section][instance_name][bandn]["alr-knee"] = settings->property(band_alr_knee[n].data()).value<double>();

    json[section][instance_name][bandn]["alr-knee-smooth"] =
        settings->property(band_alr_knee_smooth[n].data()).value<double>();

    json[section][instance_name][bandn]["limiter-mode"] =
        settings->limiterModeLabels()[settings->property(band_limiter_mode[n].data()).value<int>()].toStdString();
  }
}

void MultibandLimiterPreset::load(const nlohmann::json& json) {
  using namespace tags::multiband_limiter;

  UPDATE_PROPERTY("bypass", Bypass);
  UPDATE_PROPERTY("input-gain", InputGain);
  UPDATE_PROPERTY("output-gain", OutputGain);
  UPDATE_PROPERTY("output-limiter", OutputLimiter);
  UPDATE_PROPERTY("lookahead", Lookahead);
  UPDATE_PROPERTY("oversampling", Oversampling);
  UPDATE_PROPERTY("attack", Attack);
  UPDATE_PROPERTY("release", Release);
  UPDATE_PROPERTY("threshold", Threshold);
  UPDATE_PROPERTY("gain-boost", GainBoost);
  UPDATE_PROPERTY("stereo-link", StereoLink);
  UPDATE_PROPERTY("alr", Alr);
  UPDATE_PROPERTY("alr-attack", AlrAttack);
  UPDATE_PROPERTY("alr-release", AlrRelease);
  UPDATE_PROPERTY("alr-knee", AlrKnee);
  UPDATE_PROPERTY("alr-knee-smooth", AlrKneeSmooth);
  UPDATE_PROPERTY("input-to-sidechain", InputToSidechain);
  UPDATE_PROPERTY("input-to-link", InputToLink);
  UPDATE_PROPERTY("sidechain-to-input", SidechainToInput);
  UPDATE_PROPERTY("sidechain-to-link", SidechainToLink);
  UPDATE_PROPERTY("link-to-input", LinkToInput);
  UPDATE_PROPERTY("link-to-sidechain", LinkToSidechain);

  UPDATE_ENUM_LIKE_PROPERTY("operating-mode", OperatingMode);
  UPDATE_ENUM_LIKE_PROPERTY("limiter-mode", LimiterMode);
  UPDATE_ENUM_LIKE_PROPERTY("dithering", Dithering);
  UPDATE_ENUM_LIKE_PROPERTY("envelope-boost", EnvelopeBoost);
  UPDATE_ENUM_LIKE_PROPERTY("sidechain-source", SidechainSource);

  for (uint n = 0U; n < tags::multiband_limiter::n_bands; n++) {
    const auto nstr = util::to_string(n);
    auto jbandn = json.at(section).at(instance_name).at("band" + nstr);

    if (n > 0U) {
      settings->setProperty(
          band_enable[n].data(),
          jbandn.value("enable-band", settings->getDefaultValue(band_enable[n].data()).value<bool>()));

      settings->setProperty(
          band_split_frequency[n].data(),
          jbandn.value("split-frequency", settings->getDefaultValue(band_split_frequency[n].data()).value<double>()));
    }

    settings->setProperty(
        band_limiter_enable[n].data(),
        jbandn.value("limiter-enable", settings->getDefaultValue(band_limiter_enable[n].data()).value<bool>()));

    settings->setProperty(band_solo[n].data(),
                          jbandn.value("solo", settings->getDefaultValue(band_solo[n].data()).value<bool>()));

    settings->setProperty(band_mute[n].data(),
                          jbandn.value("mute", settings->getDefaultValue(band_mute[n].data()).value<bool>()));

    settings->setProperty(
        band_gain_boost[n].data(),
        jbandn.value("gain-boost", settings->getDefaultValue(band_gain_boost[n].data()).value<bool>()));

    settings->setProperty(band_attack[n].data(),
                          jbandn.value("attack", settings->getDefaultValue(band_attack[n].data()).value<double>()));

    settings->setProperty(band_release[n].data(),
                          jbandn.value("release", settings->getDefaultValue(band_release[n].data()).value<double>()));

    settings->setProperty(
        band_threshold[n].data(),
        jbandn.value("threshold", settings->getDefaultValue(band_threshold[n].data()).value<double>()));

    settings->setProperty(band_makeup[n].data(),
                          jbandn.value("makeup", settings->getDefaultValue(band_makeup[n].data()).value<double>()));

    settings->setProperty(
        band_sidechain_preamp[n].data(),
        jbandn.value("sidechain-preamp", settings->getDefaultValue(band_sidechain_preamp[n].data()).value<double>()));

    settings->setProperty(
        band_stereo_link[n].data(),
        jbandn.value("stereo-link", settings->getDefaultValue(band_stereo_link[n].data()).value<double>()));

    settings->setProperty(band_alr[n].data(),
                          jbandn.value("alr", settings->getDefaultValue(band_alr[n].data()).value<bool>()));

    settings->setProperty(
        band_alr_attack[n].data(),
        jbandn.value("alr-attack", settings->getDefaultValue(band_alr_attack[n].data()).value<double>()));

    settings->setProperty(
        band_alr_release[n].data(),
        jbandn.value("alr-release", settings->getDefaultValue(band_alr_release[n].data()).value<double>()));

    settings->setProperty(band_alr_knee[n].data(),
                          jbandn.value("alr-knee", settings->getDefaultValue(band_alr_knee[n].data()).value<double>()));

    settings->setProperty(
        band_alr_knee_smooth[n].data(),
        jbandn.value("alr-knee-smooth", settings->getDefaultValue(band_alr_knee_smooth[n].data()).value<double>()));

    settings->setProperty(
        band_limiter_mode[n].data(),
        settings->limiterModeLabels().indexOf(jbandn.value(
            "limiter-mode",
            settings->limiterModeLabels()[settings->getDefaultValue(band_limiter_mode[n].data()).value<int>()]
                .toStdString())));
  }
}
