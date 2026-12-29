#include "autogain_preset.hpp"
#include <QCoreApplication>
#include <QStandardPaths>
#include <QVariant>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include "db_manager.hpp"
#include "easyeffects_db_autogain.h"
#include "pipeline_type.hpp"
#include "util.hpp"

// Minimal test definitions so AutoGainPreset runs against real DbAutogain without full app bootstrap.
namespace util {
void warning(const std::string& s, source_location) {
  std::cerr << s << '\n';
}
}  // namespace util

namespace db {
Manager::Manager(QObject* parent) : QObject(parent) {}
Manager::~Manager() = default;
void Manager::saveAll() const {}
void Manager::resetAll() const {}
void Manager::enableAutosave(const bool&) {}
}  // namespace db

namespace {

void require(bool cond, const char* expr, int line) {
  if (!cond) {
    std::cerr << "FAIL util/tests/autogain_preset.cpp:" << line << ": " << expr << '\n';
    std::exit(1);
  }
}

#define CHECK(expr) require((expr), #expr, __LINE__)

auto approx_equal(double a, double b, double eps = 1e-6) -> bool {
  return std::fabs(a - b) <= eps;
}

}  // namespace

int main(int argc, char** argv) {
  QStandardPaths::setTestModeEnabled(true);
  QCoreApplication app(argc, argv);

  auto settings = std::make_unique<DbAutogain>(QStringLiteral("soe"), QStringLiteral("0"));
  settings->setDefaults();

  // Defaults must all be disabled / 0
  CHECK(settings->minimumHistory() == 0);
  CHECK(approx_equal(settings->maximumGain(), 0.0));
  CHECK(settings->resetAfterSilence() == 0);

  db::Manager::self().soePluginsDB[QStringLiteral("autogain#0")] = QVariant::fromValue(settings.get());

  AutoGainPreset preset(PipelineType::output, "autogain#0");

  nlohmann::json defaults_json;
  preset.write(defaults_json);
  CHECK(defaults_json["output"]["autogain#0"].contains("enable-maximum-gain"));
  CHECK(defaults_json["output"]["autogain#0"]["enable-maximum-gain"].is_boolean());
  CHECK(defaults_json["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == false);
  CHECK(approx_equal(defaults_json["output"]["autogain#0"]["maximum-gain"].get<double>(), 0.0));

  // Signed range boundaries (-36..+36 dB) and enabled signed values round-trip cleanly
  for (const double ceiling_db : {-36.0, -3.0, 0.0, 3.0, 36.0}) {
    const nlohmann::json signed_on = {
        {"output",
         {{"autogain#0",
           {
               {"bypass", false},
               {"input-gain", 0.0},
               {"output-gain", 0.0},
               {"target", -23.0},
               {"silence-threshold", -70.0},
               {"maximum-history", 15},
               {"minimum-history", 0},
               {"enable-maximum-gain", true},
               {"maximum-gain", ceiling_db},
               {"reset-after-silence", 0},
               {"reference", "Geometric Mean (MSI)"},
               {"force-silence", false},
           }}}}};

    preset.read(signed_on);
    CHECK(approx_equal(settings->maximumGain(), ceiling_db));

    nlohmann::json roundtrip;
    preset.write(roundtrip);
    CHECK(roundtrip["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == true);
    CHECK(approx_equal(roundtrip["output"]["autogain#0"]["maximum-gain"].get<double>(), ceiling_db));
  }

  // Direct setter range check (-36..+36 dB)
  settings->setMaximumGain(-36.0);
  CHECK(approx_equal(settings->maximumGain(), -36.0));
  settings->setMaximumGain(36.0);
  CHECK(approx_equal(settings->maximumGain(), 36.0));

  // Save new preset with trial values 3 / enabled +6 / 3 and custom independent existing values
  const nlohmann::json custom_enabled = {
      {"output",
       {{"autogain#0",
         {
             {"bypass", false},
             {"input-gain", 1.5},
             {"output-gain", -2.0},
             {"target", -18.0},
             {"silence-threshold", -65.0},
             {"maximum-history", 20},
             {"minimum-history", 3},
             {"enable-maximum-gain", true},
             {"maximum-gain", 6.0},
             {"reset-after-silence", 3},
             {"reference", "Geometric Mean (MSI)"},
             {"force-silence", true},
         }}}}};

  preset.read(custom_enabled);

  nlohmann::json saved;
  preset.write(saved);

  CHECK(saved["output"]["autogain#0"]["minimum-history"] == 3);
  CHECK(saved["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == true);
  CHECK(approx_equal(saved["output"]["autogain#0"]["maximum-gain"].get<double>(), 6.0));
  CHECK(saved["output"]["autogain#0"]["reset-after-silence"] == 3);
  CHECK(saved["output"]["autogain#0"]["maximum-history"] == 20);
  CHECK(approx_equal(saved["output"]["autogain#0"]["input-gain"].get<double>(), 1.5));
  CHECK(approx_equal(saved["output"]["autogain#0"]["output-gain"].get<double>(), -2.0));

  // Loading an old upstream preset (without the guard keys) MUST clear stale values back to disabled / 0
  const nlohmann::json legacy = {
      {"output",
       {{"autogain#0",
         {
             {"bypass", false},
             {"input-gain", 0.5},
             {"output-gain", -1.0},
             {"target", -23.0},
             {"silence-threshold", -70.0},
             {"maximum-history", 15},
             {"reference", "Geometric Mean (MSI)"},
             {"force-silence", false},
         }}}}};

  preset.read(legacy);

  CHECK(settings->minimumHistory() == 0);
  CHECK(approx_equal(settings->maximumGain(), 0.0));
  CHECK(settings->resetAfterSilence() == 0);
  CHECK(settings->maximumHistory() == 15);
  CHECK(approx_equal(settings->inputGain(), 0.5));
  CHECK(approx_equal(settings->outputGain(), -1.0));
  CHECK(approx_equal(settings->target(), -23.0));
  CHECK(approx_equal(settings->silenceThreshold(), -70.0));
  CHECK(!settings->forceSilence());

  nlohmann::json legacy_out;
  preset.write(legacy_out);
  CHECK(legacy_out["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == false);
  CHECK(approx_equal(legacy_out["output"]["autogain#0"]["maximum-gain"].get<double>(), 0.0));

  // Round-trip loading the saved new preset MUST restore 3 / enabled +6 / 3
  preset.read(saved);

  CHECK(settings->minimumHistory() == 3);
  CHECK(approx_equal(settings->maximumGain(), 6.0));
  CHECK(settings->resetAfterSilence() == 3);
  CHECK(settings->maximumHistory() == 20);
  CHECK(approx_equal(settings->inputGain(), 1.5));
  CHECK(approx_equal(settings->outputGain(), -2.0));
  CHECK(approx_equal(settings->target(), -18.0));
  CHECK(approx_equal(settings->silenceThreshold(), -65.0));
  CHECK(settings->forceSilence());

  nlohmann::json restored_out;
  preset.write(restored_out);
  CHECK(restored_out["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == true);

  // Trial positive numeric-only preset (maximum-gain > 0 without enable-maximum-gain) MUST auto-enable
  const nlohmann::json trial_positive = {
      {"output",
       {{"autogain#0",
         {
             {"bypass", false},
             {"input-gain", 0.0},
             {"output-gain", 0.0},
             {"target", -23.0},
             {"silence-threshold", -70.0},
             {"maximum-history", 15},
             {"maximum-gain", 6.0},
             {"reference", "Geometric Mean (MSI)"},
             {"force-silence", false},
         }}}}};

  preset.read(trial_positive);

  CHECK(settings->minimumHistory() == 0);
  CHECK(approx_equal(settings->maximumGain(), 6.0));
  CHECK(settings->resetAfterSilence() == 0);
  nlohmann::json trial_positive_out;
  preset.write(trial_positive_out);
  CHECK(trial_positive_out["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == true);
  CHECK(approx_equal(trial_positive_out["output"]["autogain#0"]["maximum-gain"].get<double>(), 6.0));

  // Trial numeric-only 0 dB preset (no enable-maximum-gain) MUST stay disabled
  const nlohmann::json trial_zero = {
      {"output",
       {{"autogain#0",
         {
             {"bypass", false},
             {"input-gain", 0.0},
             {"output-gain", 0.0},
             {"target", -23.0},
             {"silence-threshold", -70.0},
             {"maximum-history", 15},
             {"maximum-gain", 0.0},
             {"reference", "Geometric Mean (MSI)"},
             {"force-silence", false},
         }}}}};

  preset.read(trial_zero);

  nlohmann::json trial_zero_out;
  preset.write(trial_zero_out);
  CHECK(trial_zero_out["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == false);
  CHECK(approx_equal(trial_zero_out["output"]["autogain#0"]["maximum-gain"].get<double>(), 0.0));

  // Explicit OFF wins over positive and negative maximum-gain while preserving stored value
  for (const double stored_db : {6.0, -3.0}) {
    const nlohmann::json explicit_off = {
        {"output",
         {{"autogain#0",
           {
               {"bypass", false},
               {"input-gain", 0.0},
               {"output-gain", 0.0},
               {"target", -23.0},
               {"silence-threshold", -70.0},
               {"maximum-history", 15},
               {"enable-maximum-gain", false},
               {"maximum-gain", stored_db},
               {"reference", "Geometric Mean (MSI)"},
               {"force-silence", false},
           }}}}};

    preset.read(explicit_off);

    CHECK(approx_equal(settings->maximumGain(), stored_db));
    nlohmann::json explicit_off_out;
    preset.write(explicit_off_out);
    CHECK(explicit_off_out["output"]["autogain#0"]["enable-maximum-gain"].get<bool>() == false);
    CHECK(approx_equal(explicit_off_out["output"]["autogain#0"]["maximum-gain"].get<double>(), stored_db));
  }

  // Legacy preset without instance suffix ("autogain" instead of "autogain#0"):
  // 1) trial positive numeric-only cap auto-enables
  AutoGainPreset legacy_instance_preset(PipelineType::output, "autogain#0");
  const nlohmann::json legacy_no_suffix_trial = {
      {"output",
       {{"autogain",
         {
             {"bypass", false},
             {"input-gain", 0.0},
             {"output-gain", 0.0},
             {"target", -23.0},
             {"silence-threshold", -70.0},
             {"maximum-history", 15},
             {"maximum-gain", 3.0},
             {"reference", "Geometric Mean (MSI)"},
             {"force-silence", false},
         }}}}};

  legacy_instance_preset.read(legacy_no_suffix_trial);

  nlohmann::json legacy_trial_out;
  legacy_instance_preset.write(legacy_trial_out);
  CHECK(legacy_trial_out.is_object());
  CHECK(legacy_trial_out.contains("output"));
  CHECK(legacy_trial_out.at("output").is_object());
  CHECK(legacy_trial_out.at("output").contains("autogain"));
  const auto& legacy_trial_plugin = legacy_trial_out.at("output").at("autogain");
  CHECK(legacy_trial_plugin.is_object());
  CHECK(legacy_trial_plugin.contains("enable-maximum-gain"));
  CHECK(legacy_trial_plugin.at("enable-maximum-gain").is_boolean());
  CHECK(legacy_trial_plugin.at("enable-maximum-gain").get<bool>() == true);
  CHECK(legacy_trial_plugin.contains("maximum-gain"));
  CHECK(legacy_trial_plugin.at("maximum-gain").is_number());
  CHECK(approx_equal(legacy_trial_plugin.at("maximum-gain").get<double>(), 3.0));

  // 2) old upstream preset without instance suffix clears stale values back to disabled / 0
  const nlohmann::json legacy_no_suffix = {
      {"output",
       {{"autogain",
         {
             {"bypass", false},
             {"input-gain", 0.0},
             {"output-gain", 0.0},
             {"target", -23.0},
             {"silence-threshold", -70.0},
             {"maximum-history", 15},
             {"reference", "Geometric Mean (MSI)"},
             {"force-silence", false},
         }}}}};

  legacy_instance_preset.read(legacy_no_suffix);

  CHECK(settings->minimumHistory() == 0);
  CHECK(approx_equal(settings->maximumGain(), 0.0));
  CHECK(settings->resetAfterSilence() == 0);
  nlohmann::json legacy_no_suffix_out;
  legacy_instance_preset.write(legacy_no_suffix_out);
  CHECK(legacy_no_suffix_out.is_object());
  CHECK(legacy_no_suffix_out.contains("output"));
  CHECK(legacy_no_suffix_out.at("output").is_object());
  CHECK(legacy_no_suffix_out.at("output").contains("autogain"));
  const auto& legacy_no_suffix_plugin = legacy_no_suffix_out.at("output").at("autogain");
  CHECK(legacy_no_suffix_plugin.is_object());
  CHECK(legacy_no_suffix_plugin.contains("enable-maximum-gain"));
  CHECK(legacy_no_suffix_plugin.at("enable-maximum-gain").is_boolean());
  CHECK(legacy_no_suffix_plugin.at("enable-maximum-gain").get<bool>() == false);
  CHECK(legacy_no_suffix_plugin.contains("maximum-gain"));
  CHECK(legacy_no_suffix_plugin.at("maximum-gain").is_number());
  CHECK(approx_equal(legacy_no_suffix_plugin.at("maximum-gain").get<double>(), 0.0));

  db::Manager::self().soePluginsDB.clear();
  std::cout << "autogain preset tests passed\n";
  return 0;
}
