#pragma once
#include <QString>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include "easyeffects_db_autogain.h"
#include "pipeline_type.hpp"
#include "pw_manager.hpp"
#include "util.hpp"

class PluginBaseWorker {};

class PluginBase {
 public:
  PluginBase(std::string tag,
             QString plugin_name,
             QString plugin_package,
             QString instance_id,
             pw::Manager* pipe_manager,
             PipelineType pipe_type)
      : log_tag(std::move(tag)),
        name(std::move(plugin_name)),
        package(std::move(plugin_package)),
        instance_id(std::move(instance_id)),
        pipeline_type(pipe_type),
        pm(pipe_manager),
        baseWorker(new PluginBaseWorker) {}

  virtual ~PluginBase() { delete baseWorker; }

  const std::string log_tag;
  QString name, package, instance_id;
  PipelineType pipeline_type{};
  uint n_samples = 0U;
  uint rate = 0U;
  std::atomic<bool> bypass = {false};
  bool connected_to_pw = false;
  bool updateLevelMeters = false;
  float input_peak_left = 0.0F, input_peak_right = 0.0F;
  float output_peak_left = 0.0F, output_peak_right = 0.0F;

  virtual void reset() = 0;
  virtual void clear_data() {}
  virtual void setup() {}
  virtual void process(std::span<float>&, std::span<float>&, std::span<float>&, std::span<float>&) {}
  virtual void process(std::span<float>&,
                       std::span<float>&,
                       std::span<float>&,
                       std::span<float>&,
                       std::span<float>&,
                       std::span<float>&) {}
  virtual auto get_latency_seconds() -> float { return 0.0F; }

  void disconnect_from_pw() { connected_to_pw = false; }

 protected:
  std::mutex data_mutex;
  pw::Manager* pm = nullptr;
  float input_gain = 1.0F;
  float output_gain = 1.0F;
  PluginBaseWorker* baseWorker = nullptr;

  void stop_worker() {}

  void get_peaks(const std::span<float>& left_in,
                 const std::span<float>& right_in,
                 std::span<float>& left_out,
                 std::span<float>& right_out) {
    float in_l = 0.0F, in_r = 0.0F, out_l = 0.0F, out_r = 0.0F;
    for (size_t i = 0; i < n_samples; ++i) {
      in_l = std::max(in_l, std::fabs(left_in[i]));
      in_r = std::max(in_r, std::fabs(right_in[i]));
      out_l = std::max(out_l, std::fabs(left_out[i]));
      out_r = std::max(out_r, std::fabs(right_out[i]));
    }
    input_peak_left = util::linear_to_db(in_l);
    input_peak_right = util::linear_to_db(in_r);
    output_peak_left = util::linear_to_db(out_l);
    output_peak_right = util::linear_to_db(out_r);
  }

  void apply_gain(std::span<float>& left, std::span<float>& right, const float& gain) const {
    for (uint i = 0; i < n_samples; ++i) {
      left[i] *= gain;
      right[i] *= gain;
    }
  }

  template <typename DbClass, typename SignalPtr, typename Callback>
  void connect(DbClass* s, SignalPtr sig, Callback cb) {
    if (sig == &DbAutogain::bypassChanged) {
      s->add_callback(s->bypass_cbs, std::move(cb));
    } else if (sig == &DbAutogain::inputGainChanged) {
      s->add_callback(s->input_gain_cbs, std::move(cb));
    } else if (sig == &DbAutogain::outputGainChanged) {
      s->add_callback(s->output_gain_cbs, std::move(cb));
    } else if (sig == &DbAutogain::maximumHistoryChanged) {
      s->add_callback(s->max_history_cbs, std::move(cb));
    } else if (sig == &DbAutogain::minimumHistoryChanged) {
      s->add_callback(s->min_history_cbs, std::move(cb));
    } else if (sig == &DbAutogain::enableMaximumGainChanged) {
      s->add_callback(s->enable_max_gain_cbs, std::move(cb));
    } else if (sig == &DbAutogain::maximumGainChanged) {
      s->add_callback(s->max_gain_cbs, std::move(cb));
    } else if (sig == &DbAutogain::resetAfterSilenceChanged) {
      s->add_callback(s->reset_after_silence_cbs, std::move(cb));
    }
  }

  template <typename dbClass>
  void init_common_controls(dbClass* s) {
    bypass = s->bypass();
    input_gain = util::db_to_linear(static_cast<float>(s->inputGain()));
    output_gain = util::db_to_linear(static_cast<float>(s->outputGain()));

    connect(s, &dbClass::bypassChanged, [this, s] { bypass = s->bypass(); });
    connect(s, &dbClass::inputGainChanged, [this, s] { input_gain = util::db_to_linear(static_cast<float>(s->inputGain())); });
    connect(s, &dbClass::outputGainChanged, [this, s] { output_gain = util::db_to_linear(static_cast<float>(s->outputGain())); });
  }
};
