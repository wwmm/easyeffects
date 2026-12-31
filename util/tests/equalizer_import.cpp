// Importing equalizer files, good and damaged ones, must never crash the application (issue 4702).

#include <QCoreApplication>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include "easyeffects_db_equalizer.h"
#include "easyeffects_db_equalizer_channel.h"
#include "equalizer_apo.hpp"

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << message << '\n';

    failures++;
  }
}

auto near(double a, double b) -> bool {
  return std::abs(a - b) < 1e-3;
}

}  // namespace

int main(int argc, char* argv[]) {
  QStandardPaths::setTestModeEnabled(true);

  const QTemporaryDir folder;

  qputenv("XDG_CONFIG_HOME", folder.path().toUtf8());

  QCoreApplication app(argc, argv);

  DbEqualizer settings("test", "0");
  DbEqualizerChannel left("test", "0", "left");
  DbEqualizerChannel right("test", "0", "right");

  const auto path = folder.filePath("file.txt").toStdString();

  const auto apo = [&](const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;

    return apo::import_apo_preset(&settings, &left, &right, path);
  };

  const auto graphic = [&](const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;

    return apo::import_graphiceq_preset(&settings, &left, &right, path);
  };

  // The kind of file that AutoEq makes, also with the line ends of Windows

  for (const std::string end : {"\n", "\r\n"}) {
    check(
        apo("Preamp: -6.4 dB" + end + "Filter 1: ON LSC Fc 105 Hz Gain 5.5 dB Q 0.70" + end +
            "Filter 2: ON PK Fc 1,200 Hz Gain -3.2 dB Q 1.41" + end + "Filter 3: OFF PK Fc 50 Hz Gain 1 dB Q 1" + end),
        "a good file was refused");
    check(settings.numBands() == 3 && near(settings.inputGain(), -6.4), "wrong number of bands or preamp");
    check(near(left.band0Frequency(), 105) && near(left.band0Gain(), 5.5) && near(left.band0Q(), 0.7), "wrong band 0");
    check(near(right.band1Frequency(), 1200) && near(right.band1Gain(), -3.2), "wrong band 1");
    check(left.bandTypeLabels()[left.band0Type()] == "Lo-shelf" && left.bandTypeLabels()[left.band1Type()] == "Bell" &&
              left.bandTypeLabels()[left.band2Type()] == "Off",
          "wrong types");
    check(graphic("GraphicEQ: 20 -1.5; 1000 2; 20000 -3" + end), "a good GraphicEQ file was refused");
    check(settings.numBands() == 3 && near(left.band1Gain(), 2) && near(left.band2Gain(), -3), "wrong GraphicEQ bands");
    check(near(settings.inputGain(), 0), "the preamp of the previous file is still there");
  }

  // Every type of filter. After exporting it, the same equalizer comes back.

  for (const auto& [type, label] : std::initializer_list<std::pair<std::string, QString>>{{"PK", "Bell"},
                                                                                          {"Modal", "Bell"},
                                                                                          {"PEQ", "Bell"},
                                                                                          {"LP", "Lo-pass"},
                                                                                          {"LPQ", "Lo-pass"},
                                                                                          {"HP", "Hi-pass"},
                                                                                          {"HPQ", "Hi-pass"},
                                                                                          {"BP", "Bandpass"},
                                                                                          {"LS", "Lo-shelf"},
                                                                                          {"LSC", "Lo-shelf"},
                                                                                          {"LS 6dB", "Lo-shelf"},
                                                                                          {"LS  12dB", "Lo-shelf"},
                                                                                          {"HS", "Hi-shelf"},
                                                                                          {"HSC", "Hi-shelf"},
                                                                                          {"HS 6dB", "Hi-shelf"},
                                                                                          {"HS 12dB", "Hi-shelf"},
                                                                                          {"NO", "Notch"},
                                                                                          {"AP", "Allpass"},
                                                                                          {"XY", "Off"}}) {
    const auto state = [&] {
      return std::tuple{left.bandTypeLabels()[left.band0Type()], left.band0Frequency(), left.band0Gain(),
                        left.band0Q()};
    };

    check(apo("Preamp: -3 dB\nFilter 1: ON " + type + " Fc 500 Hz Gain 4 dB Q 2\n") && settings.numBands() == 1,
          "a filter was refused: " + type);

    const auto imported = state();

    check(std::get<0>(imported) == label, type + " became " + std::get<0>(imported).toStdString());

    if (label == "Off") {
      continue;
    }

    const auto copy = folder.filePath("copy.txt").toStdString();

    check(apo::export_apo_preset(&settings, &left, &right, copy), "it was not exported: " + type);

    apo("Filter 1: ON PK Fc 50 Hz Gain 1 dB Q 1\nFilter 2: ON PK Fc 60 Hz Gain 1 dB Q 1\n");

    check(apo::import_apo_preset(&settings, &left, &right, copy) && settings.numBands() == 1 &&
              near(settings.inputGain(), -3),
          "the exported file is not good: " + type);

    const auto again = state();

    check(std::get<0>(again) == label && std::abs(std::get<1>(again) - std::get<1>(imported)) < 0.1 &&
              std::abs(std::get<2>(again) - std::get<2>(imported)) < 0.01 &&
              std::abs(std::get<3>(again) - std::get<3>(imported)) < 0.01,
          type + " is different after exporting it: " + std::to_string(std::get<1>(imported)) + " Hz, " +
              std::to_string(std::get<2>(imported)) + " dB, Q " + std::to_string(std::get<3>(imported)) + " became " +
              std::to_string(std::get<1>(again)) + " Hz, " + std::to_string(std::get<2>(again)) + " dB, Q " +
              std::to_string(std::get<3>(again)));
  }

  // More bands than we have, and values that are out of range

  std::string many = "GraphicEQ: ";
  std::string filters;

  for (int n = 1; n <= 400; n++) {
    many += std::to_string(20 + n) + " " + std::to_string(n % 7) + ".5; ";
    filters += "Filter " + std::to_string(n) + ": ON PK Fc " + std::to_string(20 * n) + " Hz Gain 2 dB Q 1\n";
  }

  check(graphic(many) && settings.numBands() == 32, "a file with 400 GraphicEQ bands is not limited to 32");
  check(apo(filters) && settings.numBands() == 32, "a file with 400 filters is not limited to 32");
  apo("Preamp: 99999999999999999999999999 dB\nFilter: ON PK Fc 99999999 Hz Gain 99999 dB Q 99999\n");
  check(settings.inputGain() <= 36.0 && left.band0Gain() <= 36.0, "a value above the limits was accepted");

  // Files that are something else

  std::mt19937 random(1);
  std::string noise(200000, ' ');

  for (auto& c : noise) {
    c = static_cast<char>(random());
  }

  for (const std::string& text :
       {std::string(), std::string("hello"), noise, std::string(300000, 'a'), std::string(300000, '1'),
        std::string(300000, ' '), "Preamp: " + std::string(300000, '1'), "Filter 1: ON " + std::string(300000, 'P'),
        "Filter 1: ON PK Fc " + std::string(300000, '1') + " Hz", "GraphicEQ: " + std::string(300000, '1')}) {
    apo(text);
    graphic(text);
  }

  std::string endless = "GraphicEQ: ";

  for (int n = 0; n < 50000; n++) {
    endless += "1000 1; ";
  }

  graphic(endless);

  check(!apo::import_apo_preset(&settings, &left, &right, folder.path().toStdString()), "a folder was accepted");
  check(!apo::import_graphiceq_preset(&settings, &left, &right, "/nothing"), "a missing file was accepted");

  return failures == 0 ? 0 : 1;
}
