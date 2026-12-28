#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <vector>

class DbAutogain {
 public:
  void setDefaults() {
    m_bypass.store(false, std::memory_order_relaxed);
    m_inputGain.store(0.0, std::memory_order_relaxed);
    m_outputGain.store(0.0, std::memory_order_relaxed);
    m_target.store(-23.0, std::memory_order_relaxed);
    m_reference.store(3, std::memory_order_relaxed);
    m_maximumHistory.store(15, std::memory_order_relaxed);
    m_minimumHistory.store(0, std::memory_order_relaxed);
    m_enableMaximumGain.store(false, std::memory_order_relaxed);
    m_maximumGain.store(0.0, std::memory_order_relaxed);
    m_resetAfterSilence.store(0, std::memory_order_relaxed);
    m_silenceThreshold.store(-70.0, std::memory_order_relaxed);
    m_forceSilence.store(false, std::memory_order_relaxed);
    emit(bypass_cbs);
    emit(input_gain_cbs);
    emit(output_gain_cbs);
    emit(max_history_cbs);
    emit(min_history_cbs);
    emit(enable_max_gain_cbs);
    emit(max_gain_cbs);
    emit(reset_after_silence_cbs);
  }

  void disconnect() {
    std::scoped_lock<std::mutex> lock(cb_mutex);
    bypass_cbs.clear();
    input_gain_cbs.clear();
    output_gain_cbs.clear();
    max_history_cbs.clear();
    min_history_cbs.clear();
    enable_max_gain_cbs.clear();
    max_gain_cbs.clear();
    reset_after_silence_cbs.clear();
  }

  [[nodiscard]] auto bypass() const -> bool { return m_bypass.load(std::memory_order_relaxed); }
  void setBypass(bool v) {
    m_bypass.store(v, std::memory_order_relaxed);
    emit(bypass_cbs);
  }

  [[nodiscard]] auto inputGain() const -> double { return m_inputGain.load(std::memory_order_relaxed); }
  void setInputGain(double v) {
    m_inputGain.store(v, std::memory_order_relaxed);
    emit(input_gain_cbs);
  }

  [[nodiscard]] auto outputGain() const -> double { return m_outputGain.load(std::memory_order_relaxed); }
  void setOutputGain(double v) {
    m_outputGain.store(v, std::memory_order_relaxed);
    emit(output_gain_cbs);
  }

  [[nodiscard]] auto target() const -> double { return m_target.load(std::memory_order_relaxed); }
  void setTarget(double v) { m_target.store(v, std::memory_order_relaxed); }

  [[nodiscard]] auto reference() const -> int { return m_reference.load(std::memory_order_relaxed); }
  void setReference(int v) { m_reference.store(v, std::memory_order_relaxed); }

  [[nodiscard]] auto maximumHistory() const -> int { return m_maximumHistory.load(std::memory_order_relaxed); }
  void setMaximumHistory(int v) {
    m_maximumHistory.store(v, std::memory_order_relaxed);
    emit(max_history_cbs);
  }

  [[nodiscard]] auto minimumHistory() const -> int { return m_minimumHistory.load(std::memory_order_relaxed); }
  void setMinimumHistory(int v) {
    m_minimumHistory.store(v, std::memory_order_relaxed);
    emit(min_history_cbs);
  }

  [[nodiscard]] auto enableMaximumGain() const -> bool { return m_enableMaximumGain.load(std::memory_order_relaxed); }
  void setEnableMaximumGain(bool v) {
    m_enableMaximumGain.store(v, std::memory_order_relaxed);
    emit(enable_max_gain_cbs);
  }

  [[nodiscard]] auto maximumGain() const -> double { return m_maximumGain.load(std::memory_order_relaxed); }
  void setMaximumGain(double v) {
    m_maximumGain.store(v, std::memory_order_relaxed);
    emit(max_gain_cbs);
  }

  [[nodiscard]] auto resetAfterSilence() const -> int { return m_resetAfterSilence.load(std::memory_order_relaxed); }
  void setResetAfterSilence(int v) {
    m_resetAfterSilence.store(v, std::memory_order_relaxed);
    emit(reset_after_silence_cbs);
  }

  [[nodiscard]] auto silenceThreshold() const -> double { return m_silenceThreshold.load(std::memory_order_relaxed); }
  void setSilenceThreshold(double v) { m_silenceThreshold.store(v, std::memory_order_relaxed); }

  [[nodiscard]] auto forceSilence() const -> bool { return m_forceSilence.load(std::memory_order_relaxed); }
  void setForceSilence(bool v) { m_forceSilence.store(v, std::memory_order_relaxed); }

  void bypassChanged() {}
  void inputGainChanged() {}
  void outputGainChanged() {}
  void maximumHistoryChanged() {}
  void minimumHistoryChanged() {}
  void enableMaximumGainChanged() {}
  void maximumGainChanged() {}
  void resetAfterSilenceChanged() {}

  void add_callback(std::vector<std::function<void()>>& list, std::function<void()> cb) {
    std::scoped_lock<std::mutex> lock(cb_mutex);
    list.emplace_back(std::move(cb));
  }

  std::vector<std::function<void()>> bypass_cbs;
  std::vector<std::function<void()>> input_gain_cbs;
  std::vector<std::function<void()>> output_gain_cbs;
  std::vector<std::function<void()>> max_history_cbs;
  std::vector<std::function<void()>> min_history_cbs;
  std::vector<std::function<void()>> enable_max_gain_cbs;
  std::vector<std::function<void()>> max_gain_cbs;
  std::vector<std::function<void()>> reset_after_silence_cbs;

 private:
  void emit(const std::vector<std::function<void()>>& cbs) {
    std::vector<std::function<void()>> copy;
    {
      std::scoped_lock<std::mutex> lock(cb_mutex);
      copy = cbs;
    }
    for (const auto& cb : copy) {
      cb();
    }
  }

  std::mutex cb_mutex;
  std::atomic<bool> m_bypass{false};
  std::atomic<double> m_inputGain{0.0};
  std::atomic<double> m_outputGain{0.0};
  std::atomic<double> m_target{-23.0};
  std::atomic<int> m_reference{3};
  std::atomic<int> m_maximumHistory{15};
  std::atomic<int> m_minimumHistory{0};
  std::atomic<bool> m_enableMaximumGain{false};
  std::atomic<double> m_maximumGain{0.0};
  std::atomic<int> m_resetAfterSilence{0};
  std::atomic<double> m_silenceThreshold{-70.0};
  std::atomic<bool> m_forceSilence{false};
};
