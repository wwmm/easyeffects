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

#include "presets_manager.hpp"
#include <qcontainerfwd.h>
#include <qfilesystemwatcher.h>
#include <qqml.h>
#include <qsortfilterproxymodel.h>
#include <qstandardpaths.h>
#include <qtmetamacros.h>
#include <qtypes.h>
#include <qurl.h>
#include <KLocalizedString>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QTemporaryDir>
#include <algorithm>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <ranges>
#include <sndfile.hh>
#include <stdexcept>
#include <string>
#include <vector>
#include "autogain_preset.hpp"
#include "autotune_preset.hpp"
#include "bass_enhancer_preset.hpp"
#include "bass_loudness_preset.hpp"
#include "compressor_preset.hpp"
#include "config.h"
#include "convolver_preset.hpp"
#include "crossfeed_preset.hpp"
#include "crosstalk_canceller_preset.hpp"
#include "crusher_preset.hpp"
#include "crystalizer_preset.hpp"
#include "deepfilternet_preset.hpp"
#include "deesser_preset.hpp"
#include "delay_preset.hpp"
#include "easyeffects_db.h"
#include "easyeffects_db_streaminputs.h"
#include "easyeffects_db_streamoutputs.h"
#include "echo_canceller_preset.hpp"
#include "equalizer_preset.hpp"
#include "exciter_preset.hpp"
#include "expander_preset.hpp"
#include "filter_preset.hpp"
#include "gate_preset.hpp"
#include "harmonizer_preset.hpp"
#include "level_meter_preset.hpp"
#include "limiter_preset.hpp"
#include "loudness_preset.hpp"
#include "maximizer_preset.hpp"
#include "midside_equalizer_preset.hpp"
#include "multiband_compressor_preset.hpp"
#include "multiband_gate_preset.hpp"
#include "multiband_limiter_preset.hpp"
#include "pipeline_type.hpp"
#include "pitch_preset.hpp"
#include "plugin_labels.hpp"
#include "plugin_preset_base.hpp"
#include "preamp_preset.hpp"
#include "presets_autoload_manager.hpp"
#include "presets_directory_manager.hpp"
#include "presets_irs_manager.hpp"
#include "presets_list_model.hpp"
#include "presets_rnnoise_manager.hpp"
#include "reverb_preset.hpp"
#include "rnnoise_preset.hpp"
#include "speex_preset.hpp"
#include "stereo_tools_preset.hpp"
#include "tags_plugin_name.hpp"
#include "util.hpp"
#include "voice_suppressor_preset.hpp"

namespace presets {

Manager::Manager(QObject* parent)
    : QObject(parent),
      outputListModel(new ListModel(this)),
      inputListModel(new ListModel(this)),
      proxyInputListModel(inputListModel->getProxy()),
      proxyOutputListModel(outputListModel->getProxy()),
      proxyCommunityInputListModel(community_manager.get_input_model()->getProxy()),
      proxyCommunityOutputListModel(community_manager.get_output_model()->getProxy()),
      proxyAutoloadInputListModel(autoload_manager.get_input_model()->getProxy()),
      proxyAutoloadOutputListModel(autoload_manager.get_output_model()->getProxy()),
      proxyImpulseListModel(irs_manager.get_model()->getProxy()),
      proxyRNNoiseListModel(rnnoise_manager.get_model()->getProxy()) {
  refresh_list_models();

  prepare_filesystem_watchers();

  prepare_last_used_preset_key(PipelineType::input);
  prepare_last_used_preset_key(PipelineType::output);

  connect(&autoload_manager, &AutoloadManager::loadPresetRequested, this, &Manager::loadLocalPresetFile);
}

void Manager::refresh_list_models() {
  inputListModel->update(dir_manager.getLocalPresetsPaths(PipelineType::input));
  outputListModel->update(dir_manager.getLocalPresetsPaths(PipelineType::output));
}

void Manager::prepare_filesystem_watchers() {
  user_input_watcher.addPath(QString::fromStdString(dir_manager.userInputDir().string()));
  user_output_watcher.addPath(QString::fromStdString(dir_manager.userOutputDir().string()));

  connect(&user_input_watcher, &QFileSystemWatcher::directoryChanged,
          [&] { inputListModel->update(dir_manager.getLocalPresetsPaths(PipelineType::input)); });

  connect(&user_output_watcher, &QFileSystemWatcher::directoryChanged,
          [&] { outputListModel->update(dir_manager.getLocalPresetsPaths(PipelineType::output)); });
}

void Manager::prepare_last_used_preset_key(const PipelineType pipeline_type) {
  const auto preset_name =
      pipeline_type == PipelineType::input ? DbMain::lastLoadedInputPreset() : DbMain::lastLoadedOutputPreset();

  bool reset_key = true;

  if (!preset_name.isEmpty()) {
    for (const auto& p : dir_manager.getLocalPresetsPaths(pipeline_type)) {
      if (p.stem().string() == preset_name.toStdString()) {
        reset_key = false;

        break;
      }
    }
  } else {
    reset_key = false;
  }

  if (reset_key) {
    switch (pipeline_type) {
      case PipelineType::input:
        DbMain::setLastLoadedInputPreset(DbMain::defaultLastLoadedInputPresetValue());
        break;
      case PipelineType::output:
        DbMain::setLastLoadedOutputPreset(DbMain::defaultLastLoadedOutputPresetValue());
        break;
    }
  }
}

auto Manager::get_local_presets_paths(const PipelineType pipeline_type) -> QList<std::filesystem::path> {
  return dir_manager.getLocalPresetsPaths(pipeline_type);
}

void Manager::refreshCommunityPresets(const PipelineType pipeline_type) {
  community_manager.refresh_list_model(pipeline_type);
}

void Manager::save_blocklist(const PipelineType pipeline_type, nlohmann::json& json) {
  std::vector<std::string> blocklist;

  switch (pipeline_type) {
    case PipelineType::output: {
      const auto list = DbStreamOutputs::blocklist();

      for (const auto& l : list) {
        blocklist.push_back(l.toStdString());
      }

      json["output"]["blocklist"] = blocklist;

      break;
    }
    case PipelineType::input: {
      const auto list = DbStreamInputs::blocklist();

      for (const auto& l : list) {
        blocklist.push_back(l.toStdString());
      }

      json["input"]["blocklist"] = blocklist;

      break;
    }
  }
}

auto Manager::load_blocklist(const PipelineType pipeline_type, const nlohmann::json& json) -> bool {
  if (DbMain::ignorePresetBlocklist()) {
    return true;
  }

  std::vector<std::string> blocklist;

  switch (pipeline_type) {
    case PipelineType::input: {
      try {
        auto list = json.at("input").at("blocklist").get<std::vector<std::string>>();

        auto new_list = QStringList();

        for (const auto& app : list) {
          new_list.append(QString::fromStdString(app));
        }

        DbStreamInputs::setBlocklist(new_list);
      } catch (const nlohmann::json::exception& e) {
        DbStreamInputs::setBlocklist(QStringList{});

        notify_error(PresetError::blocklist_format);

        util::warning(e.what());

        return false;
      } catch (...) {
        DbStreamInputs::setBlocklist(QStringList{});

        notify_error(PresetError::blocklist_generic);

        return false;
      }

      break;
    }
    case PipelineType::output: {
      try {
        auto list = json.at("output").at("blocklist").get<std::vector<std::string>>();

        auto new_list = QStringList();

        for (const auto& app : list) {
          new_list.append(QString::fromStdString(app));
        }

        DbStreamOutputs::setBlocklist(new_list);
      } catch (const nlohmann::json::exception& e) {
        DbStreamOutputs::setBlocklist(QStringList{});

        notify_error(PresetError::blocklist_format);

        util::warning(e.what());

        return false;
      } catch (...) {
        DbStreamOutputs::setBlocklist(QStringList{});

        notify_error(PresetError::blocklist_generic);

        return false;
      }

      break;
    }
  }

  return true;
}

bool Manager::savePresetFile(const PipelineType pipeline_type, const QString& name) {
  auto json_opt = savePreset(pipeline_type);

  if (json_opt == std::nullopt) {
    return false;
  }

  auto& json = json_opt.value();

  std::filesystem::path output_file;

  switch (pipeline_type) {
    case PipelineType::output: {
      output_file =
          dir_manager.userOutputDir() / std::filesystem::path{name.toStdString() + DirectoryManager::json_ext};

      break;
    }
    case PipelineType::input: {
      output_file = dir_manager.userInputDir() / std::filesystem::path{name.toStdString() + DirectoryManager::json_ext};

      break;
    }
  }

  std::ofstream o(output_file);

  o << std::setw(4) << json << '\n';
  // std::cout << std::setw(4) << json << std::endl;
  o.close();

  if (!o) {
    util::warning(std::format("An error occurred while saving preset: {}", output_file.string()));

    return false;
  }

  util::debug(std::format("Saved preset: {}", output_file.string()));

  return true;
}

auto Manager::savePreset(const PipelineType pipeline_type) -> std::optional<nlohmann::json> {
  nlohmann::json json;

  try {
    save_blocklist(pipeline_type, json);

    switch (pipeline_type) {
      case PipelineType::output: {
        const auto plugins = DbStreamOutputs::plugins();

        std::vector<std::string> list;

        list.reserve(plugins.size());

        for (const auto& p : plugins) {
          list.push_back(p.toStdString());
        }

        json["output"]["plugins_order"] = list;
        write_plugin_labels(json["output"], DbStreamOutputs::pluginLabels().toStdString(), list);

        write_plugins_preset(pipeline_type, plugins, json);

        break;
      }
      case PipelineType::input: {
        const auto plugins = DbStreamInputs::plugins();

        std::vector<std::string> list;

        list.reserve(plugins.size());

        for (const auto& p : plugins) {
          list.push_back(p.toStdString());
        }

        json["input"]["plugins_order"] = list;
        write_plugin_labels(json["input"], DbStreamInputs::pluginLabels().toStdString(), list);

        write_plugins_preset(pipeline_type, plugins, json);

        break;
      }
    }
  } catch (...) {
    return std::nullopt;
  }

  return json;
}

bool Manager::duplicateEffect(const PipelineType pipeline_type, const uint position) {
  auto json_opt = savePreset(pipeline_type);

  if (json_opt == std::nullopt) {
    return false;
  }

  auto& json = json_opt.value();

  const auto* plugins_order_key = "plugins_order";
  const auto* pipeline_type_str = pipeline_type == PipelineType::input ? "input" : "output";

  if (!json.contains(pipeline_type_str) || !json[pipeline_type_str].is_object()) {
    return false;
  }

  auto& section = json[pipeline_type_str];

  if (!section.contains(plugins_order_key) || !section[plugins_order_key].is_array()) {
    return false;
  }

  const auto& plugins_order = section[plugins_order_key];

  if (position >= plugins_order.size()) {
    return false;
  }

  // Retrieve the selected plugin.

  if (!plugins_order[position].is_string()) {
    return false;
  }

  const auto original_name = QString::fromStdString(plugins_order[position].get<std::string>());

  const auto separator = original_name.lastIndexOf('#');

  if (separator <= 0) {
    return false;
  }

  bool ok = false;
  const auto plugin_name = original_name.first(separator);
  const auto original_instance = original_name.sliced(separator + 1).toUInt(&ok);

  if (!ok) {
    return false;
  }

  // Verify that the selected plugin exists.

  const auto original_name_str = original_name.toStdString();

  if (!section.contains(original_name_str) || !section[original_name_str].is_object()) {
    return false;
  }

  // Find the highest existing instance number.

  auto max_instance = original_instance;

  const auto prefix = plugin_name + '#';

  for (auto it = section.begin(); it != section.end(); ++it) {
    const auto key = QString::fromStdString(it.key());

    if (!key.startsWith(prefix)) {
      continue;
    }

    bool ok = false;

    const auto instance = key.sliced(prefix.size()).toUInt(&ok);

    if (ok) {
      max_instance = std::max(max_instance, instance);
    }
  }

  // Generate the new plugin name.

  const auto new_name = prefix + QString::number(max_instance + 1);
  const auto new_name_str = new_name.toStdString();

  // Duplicate the plugin JSON object.

  auto new_json = json;

  auto& new_section = new_json[pipeline_type_str];

  new_section[new_name_str] = section[original_name_str];

  // Duplicate the plugin label, if available.

  if (const auto plugins_labels_key = "plugin_labels";
      section.contains(plugins_labels_key) && section[plugins_labels_key].is_object()) {
    const auto& plugin_labels = section[plugins_labels_key];

    if (plugin_labels.contains(original_name_str)) {
      new_section[plugins_labels_key][new_name_str] = plugin_labels[original_name_str];
    }
  }

  // Insert the new plugin immediately after the original.

  auto& new_order = new_section[plugins_order_key];

  new_order.insert(new_order.begin() + static_cast<nlohmann::json::difference_type>(position + 1), new_name_str);

  // Save to the new JSON object to a temporary directory.

  const auto conf_dir =
      (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();
  const auto dir = QString::fromStdString(conf_dir);
  const QTemporaryDir temp_dir(dir + "/.XXXXXX");

  if (!temp_dir.isValid()) {
    util::warning(std::format("Failed to create temporary directory for duplicated effect: {}",
                              temp_dir.errorString().toStdString()));

    return false;
  }

  const auto temp_preset_file = std::filesystem::path(temp_dir.filePath("preset.json").toStdString());

  QFile file(temp_preset_file);

  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }

  const auto data = QByteArray::fromStdString(new_json.dump(2));

  if (file.write(data) != data.size()) {
    return false;
  }

  file.close();

  if (file.error() != QFileDevice::NoError) {
    return false;
  }

  // Load temporary preset.

  return load_preset_file(pipeline_type, temp_preset_file);
}

QString Manager::add(const PipelineType pipeline_type, const QString& name) {
  // This method assumes the filename is valid.

  constexpr auto max_rename_attempts = 100U;

  const auto presets_paths = dir_manager.getLocalPresetsPaths(pipeline_type);

  auto preset_name = name;

  for (auto i = 0U; i <= max_rename_attempts; ++i) {
    const auto name_exists = std::ranges::any_of(
        presets_paths, [&preset_name](const auto& p) { return p.stem().string() == preset_name.toStdString(); });

    if (!name_exists) {
      if (!savePresetFile(pipeline_type, preset_name)) {
        return {};
      }

      // Adding this here just to increase how frequently we update the
      // most used presets list.
      update_used_presets_list(pipeline_type, "");

      return preset_name;
    }

    // If the name already exists, try a new one.
    preset_name = QStringLiteral("%1 (%2)").arg(name).arg(i + 1U);
  }

  return {};
}

auto Manager::is_last_loaded_local_preset(const PipelineType pipeline_type, const QString& name) -> bool {
  if (pipeline_type == PipelineType::output) {
    return DbMain::lastLoadedOutputCommunityPackage().isEmpty() && name == DbMain::lastLoadedOutputPreset();
  }

  return DbMain::lastLoadedInputCommunityPackage().isEmpty() && name == DbMain::lastLoadedInputPreset();
}

bool Manager::remove(const PipelineType pipeline_type, const QString& name) {
  std::filesystem::path preset_file;

  const auto conf_dir =
      (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();

  preset_file = conf_dir / std::filesystem::path{name.toStdString() + DirectoryManager::json_ext};

  if (!QFile::exists(preset_file)) {
    return false;
  }

  std::filesystem::remove(preset_file);

  if (is_last_loaded_local_preset(pipeline_type, name)) {
    set_last_preset_keys(pipeline_type);
  }

  util::debug(std::format("Removed preset: {}", preset_file.string()));

  update_used_presets_list(pipeline_type, "");

  return true;
}

QString Manager::renameLocalPresetFile(const PipelineType pipeline_type, const QString& name, const QString& new_name) {
  /**
   * This method assumes that name and new_name are different (equality check
   * is performed outside), trimmed and without extensions.
   * This method does NOT overwrite a local preset if the new_name already
   * exists and it returns the renamed filename or an empty string in case of
   * failing/error.
   */

  const auto conf_dir =
      (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();

  const auto preset_file = conf_dir / (name.toStdString() + DirectoryManager::json_ext);
  auto renamed_name = DirectoryManager::renameFile(QString::fromStdString(preset_file.string()), new_name);
  if (renamed_name.isEmpty()) {
    util::warning(std::format("Can't rename the preset {}", name.toStdString()));
    return {};
  }

  const auto new_file = conf_dir / (renamed_name.toStdString() + DirectoryManager::json_ext);
  util::debug(std::format("Renamed preset: {} to {}", preset_file.string(), new_file.string()));

  const auto preset_name = QString::fromStdString(new_file.stem().string());

  if (is_last_loaded_local_preset(pipeline_type, name)) {
    set_last_preset_keys(pipeline_type, preset_name);
  }

  autoload_manager.renamePreset(pipeline_type, name, preset_name);

  update_used_presets_list(pipeline_type, "");

  return renamed_name;
}

auto Manager::read_effects_pipeline_from_preset(const PipelineType pipeline_type,
                                                const std::filesystem::path& input_file,
                                                nlohmann::json& json,
                                                std::vector<std::string>& plugins) -> bool {
  const auto* pipeline_type_str = (pipeline_type == PipelineType::input) ? "input" : "output";

  try {
    std::ifstream is(input_file);

    is >> json;

    for (const auto& p : json.at(pipeline_type_str).at("plugins_order").get<std::vector<std::string>>()) {
      for (const auto& v : tags::plugin_name::Model::self().getBaseNames()) {
        if (p.starts_with(v.toStdString())) {
          // Old format presets do not have the instance id number in the
          // filter names. They are equal to the base name.

          if (p != v.toStdString()) {
            plugins.push_back(p);
          } else {
            plugins.push_back(p + "#0");
          }

          break;
        }
      }
    }
  } catch (const nlohmann::json::exception& e) {
    notify_error(PresetError::pipeline_format);

    util::warning(e.what());

    return false;
  } catch (...) {
    notify_error(PresetError::pipeline_generic);

    return false;
  }

  auto new_list = QStringList();

  for (const auto& app : plugins) {
    new_list.append(QString::fromStdString(app));
  }

  switch (pipeline_type) {
    case PipelineType::input:
      DbStreamInputs::setPlugins(new_list);
      break;
    case PipelineType::output:
      DbStreamOutputs::setPlugins(new_list);
      break;
  }

  return true;
}

auto Manager::read_plugins_preset(const PipelineType pipeline_type,
                                  const std::vector<std::string>& plugins,
                                  const nlohmann::json& json) -> bool {
  for (const auto& name : plugins) {
    if (auto wrapper = create_wrapper(pipeline_type, QString::fromStdString(name)); wrapper != std::nullopt) {
      try {
        if (wrapper.has_value()) {
          wrapper.value()->read(json);
        }
      } catch (const nlohmann::json::exception& e) {
        notify_error(PresetError::plugin_format, name);

        util::warning(e.what());

        return false;
      } catch (...) {
        notify_error(PresetError::plugin_generic, name);

        return false;
      }
    }
  }

  return true;
}

void Manager::write_plugins_preset(const PipelineType pipeline_type, const QStringList& plugins, nlohmann::json& json) {
  for (const auto& name : plugins) {
    if (auto wrapper = create_wrapper(pipeline_type, name); wrapper != std::nullopt && wrapper.has_value()) {
      wrapper.value()->write(json);
    }
  }
}

auto Manager::load_preset_file(const PipelineType pipeline_type, const std::filesystem::path& input_file) -> bool {
  nlohmann::json json;

  std::vector<std::string> plugins;

  // Read effects_pipeline
  if (!read_effects_pipeline_from_preset(pipeline_type, input_file, json, plugins)) {
    return false;
  }

  // After the plugin order list, load the blocklist and then
  // apply the parameters of the loaded plugins.
  if (load_blocklist(pipeline_type, json) && read_plugins_preset(pipeline_type, plugins, json)) {
    const auto& pipeline = json.at(pipeline_type == PipelineType::input ? "input" : "output");
    const auto labels = read_plugin_labels(pipeline, plugins);
    const auto serialized_labels = QString::fromStdString(labels.dump());
    if (pipeline_type == PipelineType::input) {
      DbStreamInputs::setPluginLabels(serialized_labels);
    } else {
      DbStreamOutputs::setPluginLabels(serialized_labels);
    }
    util::debug(std::format("Successfully loaded the preset: {}", input_file.string()));

    return true;
  }

  return false;
}

bool Manager::loadLocalPresetFile(const PipelineType pipeline_type, const QString& name) {
  const auto conf_dir =
      (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();

  const auto input_file = conf_dir / std::filesystem::path{name.toStdString() + DirectoryManager::json_ext};

  // Check preset existence
  if (!QFile::exists(input_file)) {
    util::debug(std::format("Can't find the local preset \"{}\" on the filesystem", name.toStdString()));

    update_used_presets_list(pipeline_type, "");

    return false;
  }

  set_last_preset_keys(pipeline_type, name);

  const auto loaded = load_preset_file(pipeline_type, input_file);

  if (!loaded) {
    set_last_preset_keys(pipeline_type);
  } else {
    update_used_presets_list(pipeline_type, name);
  }

  return loaded;
}

bool Manager::loadCommunityPresetFile(const PipelineType pipeline_type,
                                      const QString& file_path,
                                      const QString& package_name) {
  const auto input_file = std::filesystem::path{file_path.toStdString()};

  // Check preset existence
  if (!QFile::exists(input_file)) {
    util::warning(std::format("The community preset \"{}\" does not exist on the filesystem", input_file.string()));

    return false;
  }

  set_last_preset_keys(pipeline_type, QString::fromStdString(input_file.stem().string()), package_name);

  const auto loaded = load_preset_file(pipeline_type, input_file);

  if (!loaded) {
    set_last_preset_keys(pipeline_type);
  }

  return loaded;
}

bool Manager::importPresets(const PipelineType pipeline_type, const QList<QString>& url_list) {
  return std::ranges::all_of(url_list, [&](auto u) {
    auto url = QUrl(u);

    if (url.isLocalFile()) {
      auto input_path = std::filesystem::path{url.toLocalFile().toStdString()};

      const auto conf_dir =
          (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();

      const std::filesystem::path out_path = conf_dir / input_path.filename();

      try {
        std::filesystem::copy_file(input_path, out_path, std::filesystem::copy_options::overwrite_existing);

        util::debug(std::format("Imported preset to: {}", out_path.string()));

        return true;
      } catch (const std::exception& e) {
        util::warning(std::format("Can't import preset to: {}", out_path.string()));
        util::warning(e.what());

        return false;
      }
    } else {
      util::warning(std::format("{} is not a local file!", url.toString().toStdString()));

      return false;
    }

    return false;
  });
}

bool Manager::exportPresets(const PipelineType pipeline_type, const QString& dirUrl) {
  auto url = QUrl(dirUrl);

  if (url.isLocalFile()) {
    auto output_path = std::filesystem::path{url.toLocalFile().toStdString()};

    try {
      if (!QFile::exists(output_path) || !std::filesystem::is_directory(output_path)) {
        util::warning(std::format("The directory {} does not exist!", output_path.string()));

        return false;
      }

      const auto conf_dir =
          (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();

      for (const auto& entry : std::filesystem::directory_iterator(conf_dir)) {
        if (entry.is_regular_file()) {
          const auto& preset_file = entry.path();

          const std::filesystem::path destination_file = output_path / preset_file.filename();

          std::filesystem::copy(preset_file, destination_file, std::filesystem::copy_options::overwrite_existing);
        }
      }

      util::debug(std::format("Exported presets to: {}", output_path.string()));

      return true;
    } catch (const std::exception& e) {
      util::warning(std::format("Can't export presets to: {}", output_path.string()));
      util::warning(e.what());

      return false;
    }
  }

  return false;
}

int Manager::importImpulses(const QList<QString>& url_list) {
  return irs_manager.import_impulses(url_list);
}

int Manager::importRNNoiseModel(const QList<QString>& url_list) {
  return rnnoise_manager.import_model(url_list);
}

bool Manager::removeImpulseFile(const QString& filePath) {
  return IrsManager::remove_impulse_file(filePath);
}

QString Manager::renameImpulseFile(const QString& filePath, const QString& newName) {
  return DirectoryManager::renameFile(filePath, newName);
}

bool Manager::removeRNNoiseModel(const QString& filePath) {
  return RnnoiseManager::remove_model(filePath);
}

bool Manager::importFromCommunityPackage(const PipelineType pipeline_type,
                                         const QString& file_path,
                                         const QString& package) {
  return community_manager.import_from_community_package(pipeline_type, file_path, package);
}

void Manager::addAutoload(const PipelineType pipelineType,
                          const QString& presetName,
                          const QString& deviceName,
                          const QString& deviceDescription,
                          const QString& deviceProfile) {
  autoload_manager.add(pipelineType, presetName, deviceName, deviceDescription, deviceProfile);
}

void Manager::removeAutoload(const PipelineType pipelineType,
                             const QString& presetName,
                             const QString& deviceName,
                             const QString& deviceProfile) {
  autoload_manager.remove(pipelineType, presetName, deviceName, deviceProfile);
}

void Manager::autoload(const PipelineType pipeline_type, const QString& device_name, const QString& device_route) {
  autoload_manager.load(pipeline_type, device_name, device_route);
}

void Manager::set_last_preset_keys(const PipelineType pipeline_type,
                                   const QString& preset_name,
                                   const QString& package_name) {
  // In order to avoid race conditions, the community package key should be
  // set before the preset name.

  if (package_name.isEmpty()) {
    switch (pipeline_type) {
      case PipelineType::input:
        DbMain::setLastLoadedInputCommunityPackage(DbMain::defaultLastLoadedInputCommunityPackageValue());
        break;
      case PipelineType::output:
        DbMain::setLastLoadedOutputCommunityPackage(DbMain::defaultLastLoadedOutputCommunityPackageValue());
        break;
    }
  } else {
    switch (pipeline_type) {
      case PipelineType::input:
        DbMain::setLastLoadedInputCommunityPackage(package_name);
        break;
      case PipelineType::output:
        DbMain::setLastLoadedOutputCommunityPackage(package_name);
        break;
    }
  }

  if (preset_name.isEmpty()) {
    switch (pipeline_type) {
      case PipelineType::input:
        DbMain::setLastLoadedInputPreset(DbMain::defaultLastLoadedInputPresetValue());
        break;
      case PipelineType::output:
        DbMain::setLastLoadedOutputPreset(DbMain::defaultLastLoadedOutputPresetValue());
        break;
    }
  } else {
    switch (pipeline_type) {
      case PipelineType::input:
        DbMain::setLastLoadedInputPreset(preset_name);
        break;
      case PipelineType::output:
        DbMain::setLastLoadedOutputPreset(preset_name);
        break;
    }
  }
}

auto Manager::preset_file_exists(const PipelineType pipeline_type, const std::string& name) -> bool {
  const auto conf_dir =
      (pipeline_type == PipelineType::output) ? dir_manager.userOutputDir() : dir_manager.userInputDir();

  const auto input_file = conf_dir / std::filesystem::path{name + DirectoryManager::json_ext};

  return QFile::exists(input_file);
}

void Manager::notify_error(const PresetError preset_error, const std::string& plugin_name) {
  QString plugin_translated;

  if (!plugin_name.empty()) {
    try {
      const auto base_name = tags::plugin_name::Model::self().getBaseName(QString::fromStdString(plugin_name));
      plugin_translated = tags::plugin_name::Model::self().translate(base_name) + ": ";
    } catch (std::out_of_range& e) {
      util::debug(e.what());
    }
  }

  switch (preset_error) {
    case PresetError::blocklist_format: {
      util::warning(
          "A parsing error occurred while trying to load the blocklist from the preset. The file could be invalid "
          "or corrupted. Please check its content.");

      Q_EMIT presetLoadError(i18n("Preset not loaded correctly"), i18n("Wrong format in excluded apps list"));

      break;
    }
    case PresetError::blocklist_generic: {
      util::warning("A generic error occurred while trying to load the blocklist from the preset.");

      Q_EMIT presetLoadError(i18n("Preset not loaded correctly"),
                             i18n("Generic error while loading excluded apps list"));

      break;
    }
    case PresetError::pipeline_format: {
      util::warning(
          "A parsing error occurred while trying to load the pipeline from the preset. The file could be invalid "
          "or corrupted. Please check its content.");

      Q_EMIT presetLoadError(i18n("Preset not loaded correctly"), i18n("Wrong format in effects list"));

      break;
    }
    case PresetError::pipeline_generic: {
      util::warning("A generic error occurred while trying to load the pipeline from the preset.");

      Q_EMIT presetLoadError(i18n("Preset not loaded correctly"), i18n("Generic error while loading effects list"));

      break;
    }
    case PresetError::plugin_format: {
      util::warning(
          std::format("A parsing error occurred while trying to load the {} plugin from the preset. The file could be "
                      "invalid or corrupted. Please check its content.",
                      plugin_name));

      Q_EMIT presetLoadError(i18n("Preset not loaded correctly"),
                             plugin_translated + i18n("One or more parameters have a wrong format"));

      break;
    }
    case PresetError::plugin_generic: {
      util::warning(
          std::format("A generic error occurred while trying to load the {} plugin from the preset.", plugin_name));

      Q_EMIT presetLoadError(i18n("Preset not loaded correctly"),
                             plugin_translated + i18n("Generic error while loading the effect"));

      break;
    }
    default:
      break;
  }
}

auto Manager::create_wrapper(const PipelineType pipeline_type, const QString& filter_name)
    -> std::optional<std::unique_ptr<PluginPresetBase>> {
  if (filter_name.startsWith(tags::plugin_name::BaseName::autogain)) {
    return std::make_unique<AutoGainPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::autotune)) {
    return std::make_unique<AutotunePreset>(pipeline_type, filter_name.toStdString());
  } else if (filter_name.startsWith(tags::plugin_name::BaseName::harmonizer)) {
    return std::make_unique<HarmonizerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::bassEnhancer)) {
    return std::make_unique<BassEnhancerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::bassLoudness)) {
    return std::make_unique<BassLoudnessPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::compressor)) {
    return std::make_unique<CompressorPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::convolver)) {
    return std::make_unique<ConvolverPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::crossfeed)) {
    return std::make_unique<CrossfeedPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::crosstalkCanceller)) {
    return std::make_unique<CrosstalkCancellerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::crusher)) {
    return std::make_unique<CrusherPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::crystalizer)) {
    return std::make_unique<CrystalizerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::deesser)) {
    return std::make_unique<DeesserPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::delay)) {
    return std::make_unique<DelayPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::deepfilternet)) {
    return std::make_unique<DeepFilterNetPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::echoCanceller)) {
    return std::make_unique<EchoCancellerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::equalizer)) {
    return std::make_unique<EqualizerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::midsideEqualizer)) {
    return std::make_unique<MidSideEqualizerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::exciter)) {
    return std::make_unique<ExciterPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::expander)) {
    return std::make_unique<ExpanderPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::filter)) {
    return std::make_unique<FilterPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::gate)) {
    return std::make_unique<GatePreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::levelMeter)) {
    return std::make_unique<LevelMeterPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::limiter)) {
    return std::make_unique<LimiterPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::loudness)) {
    return std::make_unique<LoudnessPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::maximizer)) {
    return std::make_unique<MaximizerPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::multibandCompressor)) {
    return std::make_unique<MultibandCompressorPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::multibandGate)) {
    return std::make_unique<MultibandGatePreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::multibandLimiter)) {
    return std::make_unique<MultibandLimiterPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::pitch)) {
    return std::make_unique<PitchPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::preamp)) {
    return std::make_unique<PreampPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::reverb)) {
    return std::make_unique<ReverbPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::rnnoise)) {
    return std::make_unique<RNNoisePreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::speex)) {
    return std::make_unique<SpeexPreset>(pipeline_type, filter_name.toStdString());

  } else if (filter_name.startsWith(tags::plugin_name::BaseName::stereoTools)) {
    return std::make_unique<StereoToolsPreset>(pipeline_type, filter_name.toStdString());
  } else if (filter_name.startsWith(tags::plugin_name::BaseName::voiceSuppressor)) {
    return std::make_unique<VoiceSuppressorPreset>(pipeline_type, filter_name.toStdString());
  }

  util::warning(std::format("The filter name {} base name could not be recognized", filter_name.toStdString()));

  return std::nullopt;
}

void Manager::update_used_presets_list(const PipelineType pipeline_type, const QString& name) {
  QList<QString> names;
  QList<int> count_list;

  names = (pipeline_type == PipelineType::input) ? DbStreamInputs::usedPresets() : DbStreamOutputs::usedPresets();

  // removing from the list presets that are not installed anymore

  names.removeIf([&](const QString& name_and_count) {
    return std::ranges::none_of(dir_manager.getLocalPresetsPaths(pipeline_type), [&](const auto p) {
      auto name = name_and_count.split(":")[0];

      return name == p.stem().string();
    });
  });

  bool contains_name = false;
  int idx = -1;

  for (auto& p : names) {
    idx++;

    if (!name.isEmpty() && p.startsWith(name)) {
      contains_name = true;

      break;
    }
  }

  if (!contains_name && !name.isEmpty()) {
    names.append(name + ":1");
  }

  if (contains_name) {
    auto name_and_count = names[idx].split(":");

    auto updated_count = name_and_count[1].toInt() + 1;

    names[idx] = QString("%1:%2").arg(name).arg(updated_count);
  }

  if (pipeline_type == PipelineType::input) {
    DbStreamInputs::setUsedPresets(names);
  } else {
    DbStreamOutputs::setUsedPresets(names);
  }

  std::multimap<int, QString> usageMap;

  for (const QString& entry : names) {
    QStringList parts = entry.split(':');

    if (parts.size() == 2) {
      int count = parts[1].toInt();

      usageMap.insert({count, parts[0]});
    }
  }

  QStringList sortedList;

  for (auto& it : std::ranges::reverse_view(usageMap)) {
    sortedList << it.second;
  }

  if (sortedList.size() > DbMain::maxMostUsedPresets()) {
    // We can't have many entries in the tray menu. There is no space for that.
    sortedList.resize(DbMain::maxMostUsedPresets());
  }

  if (pipeline_type == PipelineType::input) {
    DbStreamInputs::setMostUsedPresets(sortedList);
  } else {
    DbStreamOutputs::setMostUsedPresets(sortedList);
  }
}

}  // namespace presets
