#include "plugin_labels.hpp"
#include <iostream>

int main() {
  const std::vector<std::string> plugins{"equalizer#0", "equalizer#1", "compressor#0"};
  auto pipeline = nlohmann::json::object();
  if (!presets::read_plugin_labels(pipeline, plugins).empty()) {
    std::cerr << "Presets without plugin labels must restore the default names\n";
    return 1;
  }

  presets::write_plugin_labels(pipeline,
                              R"({"equalizer#0":"Voice","equalizer#1":"Music","equalizer#2":"Removed","compressor#0":42})",
                              plugins);
  const nlohmann::json expected{{"equalizer#0", "Voice"}, {"equalizer#1", "Music"}};
  if (presets::read_plugin_labels(pipeline, plugins) != expected) {
    std::cerr << "Preset labels must follow active effect instances and drop invalid entries\n";
    return 1;
  }
}
