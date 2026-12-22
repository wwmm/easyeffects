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

  // Defaults must all be 0 (disabled)
  CHECK(settings->minimumHistory() == 0);
  CHECK(approx_equal(settings->maximumGain(), 0.0));
  CHECK(settings->resetAfterSilence() == 0);

  db::Manager::self().soePluginsDB[QStringLiteral("autogain#0")] = QVariant::fromValue(settings.get());

  AutoGainPreset preset(PipelineType::output, "autogain#0");

  // Save new preset with trial values 3 / 6 / 3 and custom independent existing values
  settings->setBypass(false);
  settings->setInputGain(1.5);
  settings->setOutputGain(-2.0);
  settings->setTarget(-18.0);
  settings->setSilenceThreshold(-65.0);
  settings->setMaximumHistory(20);
  settings->setMinimumHistory(3);
  settings->setMaximumGain(6.0);
  settings->setResetAfterSilence(3);
  settings->setReference(3);
  settings->setForceSilence(true);

  nlohmann::json saved;
  preset.write(saved);

  CHECK(saved["output"]["autogain#0"]["minimum-history"] == 3);
  CHECK(approx_equal(saved["output"]["autogain#0"]["maximum-gain"].get<double>(), 6.0));
  CHECK(saved["output"]["autogain#0"]["reset-after-silence"] == 3);
  CHECK(saved["output"]["autogain#0"]["maximum-history"] == 20);
  CHECK(approx_equal(saved["output"]["autogain#0"]["input-gain"].get<double>(), 1.5));
  CHECK(approx_equal(saved["output"]["autogain#0"]["output-gain"].get<double>(), -2.0));

  // Loading an old preset (without the 3 new keys) MUST clear stale 3/6/3 values back to 0/0/0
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

  // Round-trip loading the saved new preset MUST restore 3 / 6 / 3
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

  // Independent opt-in: partial preset setting only maximum-gain clears the other two to 0
  const nlohmann::json partial = {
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

  preset.read(partial);

  CHECK(settings->minimumHistory() == 0);
  CHECK(approx_equal(settings->maximumGain(), 6.0));
  CHECK(settings->resetAfterSilence() == 0);

  // Legacy preset without instance suffix ("autogain" instead of "autogain#0") clears stale values too
  AutoGainPreset legacy_instance_preset(PipelineType::output, "autogain#0");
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

  db::Manager::self().soePluginsDB.clear();
  std::cout << "autogain preset tests passed\n";
  return 0;
}
