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

#include <array>

namespace tags::multiband_limiter {

// mb limiter band num const

constexpr unsigned n_bands = 8U;

// band tags

constexpr auto band_enable = std::to_array({
    {"band0Enable"},
    {"band1Enable"},
    {"band2Enable"},
    {"band3Enable"},
    {"band4Enable"},
    {"band5Enable"},
    {"band6Enable"},
    std::to_array("band7Enable"),
});

constexpr auto band_split_frequency = std::to_array({
    {"band0SplitFrequency"},
    {"band1SplitFrequency"},
    {"band2SplitFrequency"},
    {"band3SplitFrequency"},
    {"band4SplitFrequency"},
    {"band5SplitFrequency"},
    {"band6SplitFrequency"},
    std::to_array("band7SplitFrequency"),
});

constexpr auto band_limiter_enable = std::to_array({
    {"band0LimiterEnable"},
    {"band1LimiterEnable"},
    {"band2LimiterEnable"},
    {"band3LimiterEnable"},
    {"band4LimiterEnable"},
    {"band5LimiterEnable"},
    {"band6LimiterEnable"},
    std::to_array("band7LimiterEnable"),
});

constexpr auto band_solo = std::to_array({
    {"band0Solo"},
    {"band1Solo"},
    {"band2Solo"},
    {"band3Solo"},
    {"band4Solo"},
    {"band5Solo"},
    {"band6Solo"},
    std::to_array("band7Solo"),
});

constexpr auto band_mute = std::to_array({
    {"band0Mute"},
    {"band1Mute"},
    {"band2Mute"},
    {"band3Mute"},
    {"band4Mute"},
    {"band5Mute"},
    {"band6Mute"},
    std::to_array("band7Mute"),
});

constexpr auto band_sidechain_preamp = std::to_array({
    {"band0Preamp"},
    {"band1Preamp"},
    {"band2Preamp"},
    {"band3Preamp"},
    {"band4Preamp"},
    {"band5Preamp"},
    {"band6Preamp"},
    std::to_array("band7Preamp"),
});

constexpr auto band_makeup = std::to_array({
    {"band0Makeup"},
    {"band1Makeup"},
    {"band2Makeup"},
    {"band3Makeup"},
    {"band4Makeup"},
    {"band5Makeup"},
    {"band6Makeup"},
    std::to_array("band7Makeup"),
});

constexpr auto band_alr = std::to_array({
    {"band0Alr"},
    {"band1Alr"},
    {"band2Alr"},
    {"band3Alr"},
    {"band4Alr"},
    {"band5Alr"},
    {"band6Alr"},
    std::to_array("band7Alr"),
});

constexpr auto band_alr_attack = std::to_array({
    {"band0AlrAttack"},
    {"band1AlrAttack"},
    {"band2AlrAttack"},
    {"band3AlrAttack"},
    {"band4AlrAttack"},
    {"band5AlrAttack"},
    {"band6AlrAttack"},
    std::to_array("band7AlrAttack"),
});

constexpr auto band_alr_release = std::to_array({
    {"band0AlrRelease"},
    {"band1AlrRelease"},
    {"band2AlrRelease"},
    {"band3AlrRelease"},
    {"band4AlrRelease"},
    {"band5AlrRelease"},
    {"band6AlrRelease"},
    std::to_array("band7AlrRelease"),
});

constexpr auto band_alr_knee = std::to_array({
    {"band0AlrKnee"},
    {"band1AlrKnee"},
    {"band2AlrKnee"},
    {"band3AlrKnee"},
    {"band4AlrKnee"},
    {"band5AlrKnee"},
    {"band6AlrKnee"},
    std::to_array("band7AlrKnee"),
});

constexpr auto band_alr_knee_smooth = std::to_array({
    {"band0AlrKneeSmooth"},
    {"band1AlrKneeSmooth"},
    {"band2AlrKneeSmooth"},
    {"band3AlrKneeSmooth"},
    {"band4AlrKneeSmooth"},
    {"band5AlrKneeSmooth"},
    {"band6AlrKneeSmooth"},
    std::to_array("band7AlrKneeSmooth"),
});

constexpr auto band_limiter_mode = std::to_array({
    {"band0LimiterMode"},
    {"band1LimiterMode"},
    {"band2LimiterMode"},
    {"band3LimiterMode"},
    {"band4LimiterMode"},
    {"band5LimiterMode"},
    {"band6LimiterMode"},
    std::to_array("band7LimiterMode"),
});

constexpr auto band_threshold = std::to_array({
    {"band0Threshold"},
    {"band1Threshold"},
    {"band2Threshold"},
    {"band3Threshold"},
    {"band4Threshold"},
    {"band5Threshold"},
    {"band6Threshold"},
    std::to_array("band7Threshold"),
});

constexpr auto band_gain_boost = std::to_array({
    {"band0GainBoost"},
    {"band1GainBoost"},
    {"band2GainBoost"},
    {"band3GainBoost"},
    {"band4GainBoost"},
    {"band5GainBoost"},
    {"band6GainBoost"},
    std::to_array("band7GainBoost"),
});

constexpr auto band_attack = std::to_array({
    {"band0Attack"},
    {"band1Attack"},
    {"band2Attack"},
    {"band3Attack"},
    {"band4Attack"},
    {"band5Attack"},
    {"band6Attack"},
    std::to_array("band7Attack"),
});

constexpr auto band_release = std::to_array({
    {"band0Release"},
    {"band1Release"},
    {"band2Release"},
    {"band3Release"},
    {"band4Release"},
    {"band5Release"},
    {"band6Release"},
    std::to_array("band7Release"),
});

constexpr auto band_stereo_link = std::to_array({
    {"band0StereoLink"},
    {"band1StereoLink"},
    {"band2StereoLink"},
    {"band3StereoLink"},
    {"band4StereoLink"},
    {"band5StereoLink"},
    {"band6StereoLink"},
    std::to_array("band7StereoLink"),
});

// LSP port tags

constexpr auto se =
    std::to_array({{"se_0"}, {"se_1"}, {"se_2"}, {"se_3"}, {"se_4"}, {"se_5"}, {"se_6"}, std::to_array("se_7")});

constexpr auto sf =
    std::to_array({{"sf_0"}, {"sf_1"}, {"sf_2"}, {"sf_3"}, {"sf_4"}, {"sf_5"}, {"sf_6"}, std::to_array("sf_7")});

constexpr auto on =
    std::to_array({{"on_1"}, {"on_2"}, {"on_3"}, {"on_4"}, {"on_5"}, {"on_6"}, {"on_7"}, std::to_array("on_8")});

constexpr auto bs =
    std::to_array({{"bs_1"}, {"bs_2"}, {"bs_3"}, {"bs_4"}, {"bs_5"}, {"bs_6"}, {"bs_7"}, std::to_array("bs_8")});

constexpr auto bm =
    std::to_array({{"bm_1"}, {"bm_2"}, {"bm_3"}, {"bm_4"}, {"bm_5"}, {"bm_6"}, {"bm_7"}, std::to_array("bm_8")});

constexpr auto bpa = std::to_array(
    {{"bpa_1"}, {"bpa_2"}, {"bpa_3"}, {"bpa_4"}, {"bpa_5"}, {"bpa_6"}, {"bpa_7"}, std::to_array("bpa_8")});

constexpr auto bmk = std::to_array(
    {{"bmk_1"}, {"bmk_2"}, {"bmk_3"}, {"bmk_4"}, {"bmk_5"}, {"bmk_6"}, {"bmk_7"}, std::to_array("bmk_8")});

constexpr auto alr = std::to_array(
    {{"alr_1"}, {"alr_2"}, {"alr_3"}, {"alr_4"}, {"alr_5"}, {"alr_6"}, {"alr_7"}, std::to_array("alr_8")});

constexpr auto aat = std::to_array(
    {{"aat_1"}, {"aat_2"}, {"aat_3"}, {"aat_4"}, {"aat_5"}, {"aat_6"}, {"aat_7"}, std::to_array("aat_8")});

constexpr auto art = std::to_array(
    {{"art_1"}, {"art_2"}, {"art_3"}, {"art_4"}, {"art_5"}, {"art_6"}, {"art_7"}, std::to_array("art_8")});

constexpr auto akn = std::to_array(
    {{"akn_1"}, {"akn_2"}, {"akn_3"}, {"akn_4"}, {"akn_5"}, {"akn_6"}, {"akn_7"}, std::to_array("akn_8")});

constexpr auto aksm = std::to_array(
    {{"asm_1"}, {"asm_2"}, {"asm_3"}, {"asm_4"}, {"asm_5"}, {"asm_6"}, {"asm_7"}, std::to_array("asm_8")});

constexpr auto lm =
    std::to_array({{"lm_1"}, {"lm_2"}, {"lm_3"}, {"lm_4"}, {"lm_5"}, {"lm_6"}, {"lm_7"}, std::to_array("lm_8")});

constexpr auto th =
    std::to_array({{"th_1"}, {"th_2"}, {"th_3"}, {"th_4"}, {"th_5"}, {"th_6"}, {"th_7"}, std::to_array("th_8")});

constexpr auto gb =
    std::to_array({{"gb_1"}, {"gb_2"}, {"gb_3"}, {"gb_4"}, {"gb_5"}, {"gb_6"}, {"gb_7"}, std::to_array("gb_8")});

constexpr auto at =
    std::to_array({{"at_1"}, {"at_2"}, {"at_3"}, {"at_4"}, {"at_5"}, {"at_6"}, {"at_7"}, std::to_array("at_8")});

constexpr auto rt =
    std::to_array({{"rt_1"}, {"rt_2"}, {"rt_3"}, {"rt_4"}, {"rt_5"}, {"rt_6"}, {"rt_7"}, std::to_array("rt_8")});

constexpr auto bsl = std::to_array(
    {{"bsl_1"}, {"bsl_2"}, {"bsl_3"}, {"bsl_4"}, {"bsl_5"}, {"bsl_6"}, {"bsl_7"}, std::to_array("bsl_7")});

}  // namespace tags::multiband_limiter
