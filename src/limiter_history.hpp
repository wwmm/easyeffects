// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include "lv2_wrapper.hpp"

class LimiterPause {
 public:
  void paused(std::uint64_t now_ns) {
    // A pair of state changes can occur without a process call between them.
    std::uint64_t empty = 0;
    pause_ns.compare_exchange_strong(empty, now_ns);
  }

  void clear() { pause_ns.store(0); }

  auto resume(std::uint64_t now_ns, std::uint64_t last_process_ns) -> bool {
    constexpr std::uint64_t min_pause_ns = 250'000'000;
    auto paused_at = pause_ns.load();
    // A pause reported after this callback started belongs to a later callback.
    if (paused_at == 0 || paused_at > now_ns || !pause_ns.compare_exchange_strong(paused_at, 0)) {
      return false;
    }
    // Both the state transition and the last audio block must be old enough.
    const auto last_activity_ns = std::max(paused_at, last_process_ns);
    return last_process_ns != 0 && now_ns >= last_activity_ns && now_ns - last_activity_ns >= min_pause_ns;
  }

 private:
  std::atomic<std::uint64_t> pause_ns{0};
};

class LimiterHistoryDrain {
 public:
  // Bound the work on the first audio block after a pause.
  static constexpr unsigned max_quantum = 2048;
  static constexpr unsigned max_blocks = 8;
  static constexpr unsigned max_frames = 8192;

  auto run(lv2::Lv2Wrapper& limiter, unsigned latency) -> unsigned {
    const auto quantum = limiter.get_n_samples();
    if (!limiter.has_instance() || latency == 0 || quantum == 0 || quantum > max_quantum) {
      return 0;
    }

    const auto latency_blocks = 1U + ((latency - 1U) / quantum);
    if (latency_blocks > max_blocks - 2U) {
      return 0;
    }
    const auto blocks = std::max(4U, latency_blocks + 2U);
    if (blocks * quantum > max_frames || limiter.get_control_port_value("extsc") != 0.0F) {
      return 0;
    }

    auto silence = std::span(zero).first(quantum);
    auto discard_l = std::span(left).first(quantum);
    auto discard_r = std::span(right).first(quantum);
    limiter.connect_data_ports(silence, silence, discard_l, discard_r, silence, silence);
    for (unsigned block = 0; block < blocks; ++block) {
      limiter.run();
    }
    return blocks;
  }

 private:
  std::array<float, max_quantum> zero{};
  std::array<float, max_quantum> left{};
  std::array<float, max_quantum> right{};
};
