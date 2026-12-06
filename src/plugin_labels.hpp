#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace presets {

inline auto select_plugin_labels(const nlohmann::json& labels, const std::vector<std::string>& plugins)
    -> nlohmann::json {
  auto selected = nlohmann::json::object();
  if (!labels.is_object()) {
    return selected;
  }

  for (const auto& plugin : plugins) {
    const auto label = labels.find(plugin);
    if (label != labels.end() && label->is_string() && !label->get_ref<const std::string&>().empty()) {
      selected[plugin] = *label;
    }
  }
  return selected;
}

inline auto read_plugin_labels(const nlohmann::json& pipeline, const std::vector<std::string>& plugins)
    -> nlohmann::json {
  return select_plugin_labels(pipeline.value("plugin_labels", nlohmann::json::object()), plugins);
}

inline void write_plugin_labels(nlohmann::json& pipeline,
                                const std::string& stored_labels,
                                const std::vector<std::string>& plugins) {
  auto labels = select_plugin_labels(nlohmann::json::parse(stored_labels, nullptr, false), plugins);
  if (!labels.empty()) {
    pipeline["plugin_labels"] = labels;
  }
}

}  // namespace presets
