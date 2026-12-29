#include <QFile>
#include <QTemporaryDir>
#include <fstream>
#include "presets_directory_manager.hpp"
#include "util.hpp"

int main() {
  using presets::DirectoryManager;

  QTemporaryDir dir;
  if (!dir.isValid()) {
    return 1;
  }

  const auto source = dir.filePath("Studio.irs");
  const auto taken = dir.filePath("Room.irs");
  const auto numbered = dir.filePath("Room (1).irs");
  std::ofstream(source.toStdString()) << "A";
  std::ofstream(taken.toStdString()) << "B";

  const auto renamed = DirectoryManager::renameFile(source, "Room");
  if (std::ifstream(taken.toStdString()).get() != 'B' || std::ifstream(numbered.toStdString()).get() != 'A' ||
      renamed != "Room (1)" || QFile::exists(source)) {
    util::warning("Renaming to an existing impulse must keep both files and return the numbered name");
    return 1;
  }

  const auto sofa = dir.filePath("Hall.sofa");
  std::ofstream(sofa.toStdString()) << "C";
  if (DirectoryManager::renameFile(sofa, "Room") != "Room (2)" || !QFile::exists(dir.filePath("Room (2).sofa"))) {
    util::warning("IRS and SOFA impulses share the same list of names");
    return 1;
  }

  QTemporaryDir temp(dir.filePath(".XXXXXX"));
  if (!temp.isValid()) {
    return 1;
  }

  const auto combined = temp.filePath("Room.irs");
  std::ofstream(combined.toStdString()) << "D";
  if (DirectoryManager::renameFile(combined, "Room", dir.path()) != "Room (3)" || QFile::exists(combined)) {
    util::warning("A combined impulse must skip taken IRS and SOFA names");
    return 1;
  }

  if (std::ifstream(taken.toStdString()).get() != 'B' || std::ifstream(numbered.toStdString()).get() != 'A' ||
      std::ifstream(dir.filePath("Room (2).sofa").toStdString()).get() != 'C' ||
      std::ifstream(dir.filePath("Room (3).irs").toStdString()).get() != 'D') {
    util::warning("Saving a combined impulse must keep all four files intact");
    return 1;
  }

  if (DirectoryManager::renameFile(numbered, "Room 1.5") != "Room 1.5" ||
      !QFile::exists(dir.filePath("Room 1.5.irs"))) {
    util::warning("A dot in the new name must not replace the file extension");
    return 1;
  }

  const auto preset = dir.filePath("Studio.json");
  const auto existing = dir.filePath("Room.json");
  std::ofstream(preset.toStdString()) << "D";
  std::ofstream(existing.toStdString()) << "E";
  if (DirectoryManager::renameFile(preset, "Room") != "Room-1" || std::ifstream(existing.toStdString()).get() != 'E' ||
      std::ifstream(dir.filePath("Room-1.json").toStdString()).get() != 'D') {
    util::warning("A preset with a taken name must keep the -1 suffix convention");
    return 1;
  }
}
