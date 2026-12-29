#pragma once
#include <string>
#include "easyeffects_db_autogain.h"
#include "pipeline_type.hpp"

namespace db {

class Manager {
 public:
  static auto self() -> Manager& {
    static Manager m;
    return m;
  }

  template <typename T>
  auto get_plugin_db(PipelineType, const std::string&) -> T* {
    return autogain_db;
  }

  DbAutogain* autogain_db = nullptr;
};

}  // namespace db
