#include "autogain.hpp"
#include <ebur128.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <numbers>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "db_manager.hpp"
#include "easyeffects_db_autogain.h"
#include "pw_manager.hpp"

namespace {

void require(bool cond, const char* expr, int line) {
  if (!cond) {
    std::cerr << "FAIL util/tests/autogain_dsp.cpp:" << line << ": " << expr << '\n';
    std::exit(1);
  }
}

// Always active even when compiled with -DNDEBUG.
#define CHECK(expr) require((expr), #expr, __LINE__)

auto db_to_amp(double db) -> double {
  return std::pow(10.0, db / 20.0);
}

std::mutex g_wrap_mu;
std::condition_variable g_wrap_cv;
ebur128_state* g_last_inited_state = nullptr;
int g_last_state_max_hist_calls = 0;
uint64_t g_init_entered = 0;
uint64_t g_published_count = 0;
unsigned long g_last_published_rate = 0;
bool g_hold_init = false;

#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
std::atomic<bool> g_use_fake_clock{false};
std::atomic<int64_t> g_fake_steady_ns{100'000'000'000LL};

class FakeClockScope {
 public:
  explicit FakeClockScope(int64_t start_ns = 100'000'000'000LL) {
    g_fake_steady_ns.store(start_ns, std::memory_order_relaxed);
    g_use_fake_clock.store(true, std::memory_order_release);
  }

  ~FakeClockScope() { g_use_fake_clock.store(false, std::memory_order_release); }

  FakeClockScope(const FakeClockScope&) = delete;
  auto operator=(const FakeClockScope&) -> FakeClockScope& = delete;

  void advance_ns(int64_t delta_ns) const { g_fake_steady_ns.fetch_add(delta_ns, std::memory_order_relaxed); }
};
#endif

auto current_published_count() -> uint64_t {
  std::scoped_lock<std::mutex> lk(g_wrap_mu);
  return g_published_count;
}

auto current_init_entered() -> uint64_t {
  std::scoped_lock<std::mutex> lk(g_wrap_mu);
  return g_init_entered;
}

void set_hold_init(bool hold) {
  {
    std::scoped_lock<std::mutex> lk(g_wrap_mu);
    g_hold_init = hold;
  }
  if (!hold) {
    g_wrap_cv.notify_all();
  }
}

void wait_init_entered(uint64_t prev_entered) {
  std::unique_lock<std::mutex> lk(g_wrap_mu);
  const auto deadline = std::chrono::system_clock::now() + std::chrono::seconds(5);
  const bool ok = g_wrap_cv.wait_until(lk, deadline, [&] { return g_init_entered > prev_entered; });
  CHECK(ok && "timed out waiting for ebur128_init entry");
}

void fence_worker_mutex(Autogain& ag, size_t n_samples) {
  // Acquire and release data_mutex via bypassed process() to guarantee the worker exited its
  // critical section and ebur128_ready == true is visible, without touching clock or libebur128.
  std::vector<float> z_l(n_samples, 0.0F), z_r(n_samples, 0.0F), o_l(n_samples, 0.0F), o_r(n_samples, 0.0F);
  auto sl_in = std::span<float>(z_l);
  auto sr_in = std::span<float>(z_r);
  auto sl_out = std::span<float>(o_l);
  auto sr_out = std::span<float>(o_r);
  ag.bypass = true;
  ag.process(sl_in, sr_in, sl_out, sr_out);
  ag.bypass = false;
}

void wait_reinit_published(Autogain& ag, size_t n_samples, uint64_t prev_published) {
  {
    std::unique_lock<std::mutex> lk(g_wrap_mu);
    const auto deadline = std::chrono::system_clock::now() + std::chrono::seconds(5);
    const bool ok = g_wrap_cv.wait_until(lk, deadline, [&] { return g_published_count > prev_published; });
    CHECK(ok && "timed out waiting for ebur128 worker publication");
  }
  fence_worker_mutex(ag, n_samples);
}

void wait_reinit_published_for_rate(Autogain& ag, size_t n_samples, unsigned long expected_rate, uint64_t prev_published) {
  {
    std::unique_lock<std::mutex> lk(g_wrap_mu);
    const auto deadline = std::chrono::system_clock::now() + std::chrono::seconds(5);
    const bool ok = g_wrap_cv.wait_until(
        lk, deadline, [&] { return g_published_count > prev_published && g_last_published_rate == expected_rate; });
    CHECK(ok && "timed out waiting for ebur128 worker publication for rate");
  }
  fence_worker_mutex(ag, n_samples);
}

struct StereoSine {
  double rate;
  double freq;
  double amp_l;
  double amp_r;
  double phase_r;
  uint64_t idx = 0;

  void fill(std::vector<float>& l, std::vector<float>& r) {
    for (size_t i = 0; i < l.size(); ++i) {
      const double phase = 2.0 * std::numbers::pi * freq * static_cast<double>(idx++) / rate;
      l[i] = static_cast<float>(amp_l * std::sin(phase));
      r[i] = static_cast<float>(amp_r * std::sin(phase + phase_r));
    }
  }
};

struct BlockMetrics {
  double max_ratio_l = 0.0;
  double max_ratio_r = 0.0;
  double peak_in_l = 0.0;
  double peak_in_r = 0.0;
  double peak_out_l = 0.0;
  double peak_out_r = 0.0;
  bool any_boost = false;
  bool all_finite = true;
};

auto run_block(Autogain& ag,
               std::vector<float>& in_l,
               std::vector<float>& in_r,
               std::vector<float>& out_l,
               std::vector<float>& out_r) -> BlockMetrics {
  auto sl_in = std::span<float>(in_l);
  auto sr_in = std::span<float>(in_r);
  auto sl_out = std::span<float>(out_l);
  auto sr_out = std::span<float>(out_r);
  ag.process(sl_in, sr_in, sl_out, sr_out);

  BlockMetrics m;
  for (size_t i = 0; i < in_l.size(); ++i) {
    if (!std::isfinite(out_l[i]) || !std::isfinite(out_r[i])) {
      m.all_finite = false;
    }
    const double il = std::fabs(static_cast<double>(in_l[i]));
    const double ir = std::fabs(static_cast<double>(in_r[i]));
    const double ol = std::fabs(static_cast<double>(out_l[i]));
    const double or_ = std::fabs(static_cast<double>(out_r[i]));
    m.peak_in_l = std::max(m.peak_in_l, il);
    m.peak_in_r = std::max(m.peak_in_r, ir);
    m.peak_out_l = std::max(m.peak_out_l, ol);
    m.peak_out_r = std::max(m.peak_out_r, or_);
    if (il > 1e-4) {
      m.max_ratio_l = std::max(m.max_ratio_l, ol / il);
    }
    if (ir > 1e-4) {
      m.max_ratio_r = std::max(m.max_ratio_r, or_ / ir);
    }
    if (ol > il * 1.0001 + 1e-6 || or_ > ir * 1.0001 + 1e-6) {
      m.any_boost = true;
    }
  }
  return m;
}

#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
auto run_block_at(const FakeClockScope& clk,
                  int64_t spacing_ns,
                  Autogain& ag,
                  std::vector<float>& in_l,
                  std::vector<float>& in_r,
                  std::vector<float>& out_l,
                  std::vector<float>& out_r) -> BlockMetrics {
  clk.advance_ns(spacing_ns);
  return run_block(ag, in_l, in_r, out_l, out_r);
}
#endif

void test_warmup_straddle_attenuation_cap_and_fixed_gain() {
  const double max_six_db = std::pow(10.0, 6.0 / 20.0);

  // 48 kHz / 480 samples: exact 300-block hold, block 301 boosts, cap <= +6 dB
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 300; ++i) {
      quiet.fill(in_l, in_r);
      const auto m = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(m.all_finite);
      CHECK(!m.any_boost);
      CHECK(m.max_ratio_l <= 1.0001 && m.max_ratio_r <= 1.0001);
    }

    quiet.fill(in_l, in_r);
    const auto b301 = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01);

    BlockMetrics last = b301;
    for (int i = 0; i < 150; ++i) {
      quiet.fill(in_l, in_r);
      last = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(last.max_ratio_l <= max_six_db + 0.001 && last.max_ratio_r <= max_six_db + 0.001);
    }
    CHECK(last.max_ratio_l > 1.9 && last.max_ratio_r > 1.9);

    // Fixed outputGain (+3 dB) remains independent of automatic +6 dB cap (~+9 dB total)
    settings.setOutputGain(3.0);
    quiet.fill(in_l, in_r);
    const auto fixed_out = run_block(ag, in_l, in_r, out_l, out_r);
    const double expected_9db = std::pow(10.0, 9.0 / 20.0);
    CHECK(fixed_out.max_ratio_l > expected_9db - 0.05 && fixed_out.max_ratio_l < expected_9db + 0.05);
    CHECK(fixed_out.max_ratio_r > expected_9db - 0.05 && fixed_out.max_ratio_r < expected_9db + 0.05);
  }

  // Straddling blocks (48 kHz / 1024 -> 141 hold blocks; 44.1 kHz / 512 -> 259 hold blocks)
  // plus attenuation allowed immediately during warmup
  {
    struct Cfg {
      uint rate;
      uint n_samples;
      int hold_blocks;
    };
    const Cfg cfgs[] = {{48000U, 1024U, 141}, {44100U, 512U, 259}};
    for (const auto& cfg : cfgs) {
      DbAutogain settings;
      settings.setDefaults();
      settings.setMinimumHistory(3);
      settings.setEnableMaximumGain(true);
      settings.setMaximumGain(6.0);
      settings.setResetAfterSilence(3);
      db::Manager::self().autogain_db = &settings;
      pw::Manager pm;
      Autogain ag("soe: ", &pm, PipelineType::output, "0");
      ag.rate = cfg.rate;
      ag.n_samples = cfg.n_samples;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published(ag, cfg.n_samples, pub0);

      std::vector<float> in_l(cfg.n_samples), in_r(cfg.n_samples), out_l(cfg.n_samples), out_r(cfg.n_samples);
      StereoSine quiet{static_cast<double>(cfg.rate), 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

      for (int i = 0; i < cfg.hold_blocks; ++i) {
        quiet.fill(in_l, in_r);
        const auto m = run_block(ag, in_l, in_r, out_l, out_r);
        CHECK(!m.any_boost);
      }
      quiet.fill(in_l, in_r);
      const auto after = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(after.max_ratio_l > 1.01 && after.max_ratio_r > 1.01);
    }

    // Attenuation during warmup must not be forced to 1.0
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    StereoSine loud{48000.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5), 0.7};
    BlockMetrics atten{};
    for (int i = 0; i < 60; ++i) {
      loud.fill(in_l, in_r);
      atten = run_block(ag, in_l, in_r, out_l, out_r);
    }
    CHECK(atten.max_ratio_l < 0.5 && atten.max_ratio_r < 0.5);
  }
}

void test_rate_change_rebuild_clears_boost_preserves_atten_and_cap() {
  const double max_six_db = std::pow(10.0, 6.0 / 20.0);

  // Baseline fresh instance at 44.1 kHz / 441 samples (prev_gain == 1.0, cold meter)
  double fresh_b0_l = 0.0;
  double fresh_b0_r = 0.0;
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(0);
    settings.setMaximumGain(0.0);
    settings.setResetAfterSilence(0);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 441U, pub0);

    std::vector<float> in_l(441), in_r(441), out_l(441), out_r(441);
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in_l, in_r);
    const auto m = run_block(ag, in_l, in_r, out_l, out_r);
    fresh_b0_l = m.max_ratio_l;
    fresh_b0_r = m.max_ratio_r;
  }

  // 0/0/3 warmed boost -> rate change ALONE (no pause) clears prev_gain & internal_output_gain to 1.0
  // and MUST NOT arm partial meter window correction (matches cold meter).
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(0);
    settings.setMaximumGain(0.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    BlockMetrics warmed{};
    for (int i = 0; i < 200; ++i) {
      quiet48.fill(in48_l, in48_r);
      warmed = run_block(ag, in48_l, in48_r, out48_l, out48_r);
    }
    CHECK(warmed.max_ratio_l > 2.5 && warmed.max_ratio_r > 2.5);

    const uint64_t pub_rc = current_published_count();
    ag.rate = 44100U;
    ag.n_samples = 441U;
    ag.setup();
    CHECK(ag.getOutputGainLevel() <= 0.001F);
    wait_reinit_published(ag, 441U, pub_rc);

    quiet44.fill(in44_l, in44_r);
    const auto post_b0 = run_block(ag, in44_l, in44_r, out44_l, out44_r);
    CHECK(std::fabs(post_b0.max_ratio_l - fresh_b0_l) < 1e-4);
    CHECK(std::fabs(post_b0.max_ratio_r - fresh_b0_r) < 1e-4);

    BlockMetrics post_final = post_b0;
    for (int i = 0; i < 200; ++i) {
      quiet44.fill(in44_l, in44_r);
      post_final = run_block(ag, in44_l, in44_r, out44_l, out44_r);
    }
    CHECK(post_final.max_ratio_l > 2.5 && post_final.max_ratio_r > 2.5);
  }

  // 0/0/3 attenuation preserved on rate change; 0/6/3 and 0/6/0 cap preserved on rate change
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(0);
    settings.setMaximumGain(0.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    StereoSine loud48{48000.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5), 0.7};
    StereoSine loud44{44100.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5), 0.7};

    for (int i = 0; i < 200; ++i) {
      loud48.fill(in48_l, in48_r);
      run_block(ag, in48_l, in48_r, out48_l, out48_r);
    }
    const uint64_t pub1 = current_published_count();
    ag.rate = 44100U;
    ag.n_samples = 441U;
    ag.setup();
    CHECK(ag.getOutputGainLevel() < -9.0F);
    wait_reinit_published(ag, 441U, pub1);
    loud44.fill(in44_l, in44_r);
    const auto atten_post = run_block(ag, in44_l, in44_r, out44_l, out44_r);
    CHECK(atten_post.max_ratio_l < 0.35 && atten_post.max_ratio_r < 0.35);

    // 0/6/3 rebuild clears positive gain and re-caps <= +6 dB
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 200; ++i) {
      quiet44.fill(in44_l, in44_r);
      run_block(ag, in44_l, in44_r, out44_l, out44_r);
    }
    const uint64_t pub2 = current_published_count();
    ag.rate = 48000U;
    ag.n_samples = 480U;
    ag.setup();
    CHECK(ag.getOutputGainLevel() <= 0.001F);
    wait_reinit_published(ag, 480U, pub2);
    BlockMetrics cap063{};
    for (int i = 0; i < 200; ++i) {
      quiet48.fill(in48_l, in48_r);
      cap063 = run_block(ag, in48_l, in48_r, out48_l, out48_r);
      CHECK(cap063.max_ratio_l <= max_six_db + 0.001 && cap063.max_ratio_r <= max_six_db + 0.001);
    }
    CHECK(cap063.max_ratio_l > 1.9);

    // 0/6/0 rebuild preserves cap <= +6 dB
    settings.setResetAfterSilence(0);
    const uint64_t pub3 = current_published_count();
    ag.rate = 44100U;
    ag.n_samples = 441U;
    ag.setup();
    CHECK(ag.getOutputGainLevel() <= 6.001F);
    wait_reinit_published(ag, 441U, pub3);
    quiet44.fill(in44_l, in44_r);
    const auto cap060 = run_block(ag, in44_l, in44_r, out44_l, out44_r);
    CHECK(cap060.max_ratio_l <= max_six_db + 0.001 && cap060.max_ratio_r <= max_six_db + 0.001);
  }
}

void test_negative_controls_and_qualifying_window_correction() {
  // Capture cold-meter baseline on 44.1 kHz / 441 samples quiet sine (phase 0)
  double cold_b0_l = 0.0;
  double cold_b0_r = 0.0;
  float cold_momentary = 0.0F;
  float cold_shortterm = 0.0F;
  float cold_loudness = 0.0F;
  {
    DbAutogain settings;
    settings.setDefaults();
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 441U, pub0);

    std::vector<float> in_l(441), in_r(441), out_l(441), out_r(441);
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in_l, in_r);
    const auto m = run_block(ag, in_l, in_r, out_l, out_r);
    cold_b0_l = m.max_ratio_l;
    cold_b0_r = m.max_ratio_r;
    cold_momentary = ag.getMomentaryLevel();
    cold_shortterm = ag.getShorttermLevel();
    cold_loudness = ag.getLoudnessLevel();
    CHECK(cold_b0_l > 1.5 && cold_b0_r > 1.5);
  }

  // Negative control 1: Cold start with resetAfterSilence enabled (0/0/3) MUST NOT apply partial window correction
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 441U, pub0);

    std::vector<float> in_l(441), in_r(441), out_l(441), out_r(441);
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in_l, in_r);
    const auto m = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(std::fabs(m.max_ratio_l - cold_b0_l) < 1e-4);
    CHECK(std::fabs(m.max_ratio_r - cold_b0_r) < 1e-4);
  }

  // Negative control 2: Manual resetHistory() with 0/0/3 MUST NOT apply partial window correction
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 441U, pub0);

    std::vector<float> in_l(441), in_r(441), out_l(441), out_r(441);
    StereoSine warm44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 200; ++i) {
      warm44.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }

    const uint64_t pub1 = current_published_count();
    ag.resetHistory();
    wait_reinit_published(ag, 441U, pub1);

    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in_l, in_r);
    const auto m = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(std::fabs(m.max_ratio_l - cold_b0_l) < 1e-4);
    CHECK(std::fabs(m.max_ratio_r - cold_b0_r) < 1e-4);
  }

  // Positive control A: Continuous qualifying silence (300 x 10ms = 3.0s) under 0/0/3 vs 3/6/3
  //   - 0/0/3: immediate smooth boost on first valid quiet input (1.01 < ratio < 1.3, NO implicit hold),
  //            raw display measurements preserved, attenuation works immediately, eventual full boost + expiration.
  //   - 3/6/3: full 300-block hold, boost on block 301, capped <= +6 dB.
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 441U, pub0);

    std::vector<float> in_l(441), in_r(441), out_l(441), out_r(441);
    std::vector<float> z_l(441, 0.0F), z_r(441, 0.0F);
    StereoSine warm44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 200; ++i) {
      warm44.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }

    const uint64_t pub_sil = current_published_count();
    for (int i = 0; i < 300; ++i) {
      run_block(ag, z_l, z_r, out_l, out_r);
    }
    wait_reinit_published(ag, 441U, pub_sil);

    // First valid quiet input boosts immediately and smoothly (no implicit hold, no cold spike)
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in_l, in_r);
    const auto b0 = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(b0.max_ratio_l > 1.01 && b0.max_ratio_l < 1.3);
    CHECK(b0.max_ratio_r > 1.01 && b0.max_ratio_r < 1.3);

    // Raw measurements / display preserved (not overwritten with partial-window-corrected values)
    CHECK(std::fabs(ag.getMomentaryLevel() - cold_momentary) < 1e-3F);
    CHECK(std::fabs(ag.getShorttermLevel() - cold_shortterm) < 1e-3F);
    CHECK(std::fabs(ag.getLoudnessLevel() - cold_loudness) < 1e-3F);

    // Eventual boost climbs smoothly past 2.5x and converges to true steady state (~4.32x) after 3.0s window expires
    BlockMetrics last = b0;
    for (int i = 0; i < 320; ++i) {
      quiet44.fill(in_l, in_r);
      last = run_block(ag, in_l, in_r, out_l, out_r);
    }
    CHECK(last.max_ratio_l > 4.2 && last.max_ratio_l < 4.5);
    CHECK(last.max_ratio_r > 4.2 && last.max_ratio_r < 4.5);

    // Qualifying silence followed by disabling reset (3 -> 0) disarms correction
    const uint64_t pub_sil2 = current_published_count();
    for (int i = 0; i < 300; ++i) {
      run_block(ag, z_l, z_r, out_l, out_r);
    }
    wait_reinit_published(ag, 441U, pub_sil2);
    settings.setResetAfterSilence(0);

    StereoSine quiet44_dis{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44_dis.fill(in_l, in_r);
    const auto b0_dis = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(std::fabs(b0_dis.max_ratio_l - cold_b0_l) < 1e-4);
    CHECK(std::fabs(b0_dis.max_ratio_r - cold_b0_r) < 1e-4);

    // Qualifying silence followed by loud returning signal immediately attenuates (never boosts)
    settings.setResetAfterSilence(3);
    const uint64_t pub_sil3 = current_published_count();
    for (int i = 0; i < 300; ++i) {
      run_block(ag, z_l, z_r, out_l, out_r);
    }
    wait_reinit_published(ag, 441U, pub_sil3);

    StereoSine loud44{44100.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5), 0.7};
    loud44.fill(in_l, in_r);
    const auto loud_b0 = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(!loud_b0.any_boost && loud_b0.max_ratio_l < 1.0 && loud_b0.max_ratio_r < 1.0);
    BlockMetrics loud_final = loud_b0;
    for (int i = 0; i < 60; ++i) {
      loud44.fill(in_l, in_r);
      loud_final = run_block(ag, in_l, in_r, out_l, out_r);
    }
    CHECK(loud_final.max_ratio_l < 0.35 && loud_final.max_ratio_r < 0.35);
  }

  // Minimum enabled (3/6/3) after continuous qualifying silence holds 300 blocks then boosts capped <= +6 dB
  {
    const double max_six_db = std::pow(10.0, 6.0 / 20.0);
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    std::vector<float> z_l(480, 0.0F), z_r(480, 0.0F);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 450; ++i) {
      quiet48.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }

    const uint64_t pub_sil = current_published_count();
    for (int i = 0; i < 300; ++i) {
      run_block(ag, z_l, z_r, out_l, out_r);
    }
    wait_reinit_published(ag, 480U, pub_sil);

    for (int i = 0; i < 300; ++i) {
      quiet48.fill(in_l, in_r);
      const auto m = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(!m.any_boost && m.max_ratio_l <= 1.0001 && m.max_ratio_r <= 1.0001);
    }
    quiet48.fill(in_l, in_r);
    const auto b301 = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01);
    BlockMetrics last = b301;
    for (int i = 0; i < 150; ++i) {
      quiet48.fill(in_l, in_r);
      last = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(last.max_ratio_l <= max_six_db + 0.001 && last.max_ratio_r <= max_six_db + 0.001);
    }
    CHECK(last.max_ratio_l > 1.9 && last.max_ratio_r > 1.9);
  }

#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
  // Simultaneous rate change + qualifying pause (delayed rebuild AND fast publication),
  // negative control (rate change + short 2.0s pause), and mixed silence + gap + rate change
  {
    constexpr int64_t kBlockNs = 10'000'000LL;

    // 1. Simultaneous rate change + 3.5s pause with delayed rebuild (0/0/3)
    {
      FakeClockScope clk;
      DbAutogain settings;
      settings.setDefaults();
      settings.setResetAfterSilence(3);
      db::Manager::self().autogain_db = &settings;
      pw::Manager pm;
      Autogain ag("soe: ", &pm, PipelineType::output, "0");
      ag.rate = 48000U;
      ag.n_samples = 480U;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published(ag, 480U, pub0);

      std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
      std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
      StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
      StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

      for (int i = 0; i < 200; ++i) {
        quiet48.fill(in48_l, in48_r);
        run_block_at(clk, kBlockNs, ag, in48_l, in48_r, out48_l, out48_r);
      }

      const uint64_t pub_b = current_published_count();
      const uint64_t ent_b = current_init_entered();
      set_hold_init(true);
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
      wait_init_entered(ent_b);

      for (int i = 0; i < 5; ++i) {
        quiet44.fill(in44_l, in44_r);
        const auto m = run_block_at(clk, (i == 0) ? 3'500'000'000LL : kBlockNs, ag, in44_l, in44_r, out44_l, out44_r);
        CHECK(!m.any_boost && m.max_ratio_l <= 1.0001 && m.max_ratio_r <= 1.0001);
      }

      set_hold_init(false);
      wait_reinit_published(ag, 441U, pub_b);

      quiet44.fill(in44_l, in44_r);
      const auto post_b0 = run_block_at(clk, kBlockNs, ag, in44_l, in44_r, out44_l, out44_r);
      CHECK(post_b0.max_ratio_l > 1.01 && post_b0.max_ratio_l < 1.3);
      CHECK(post_b0.max_ratio_r > 1.01 && post_b0.max_ratio_r < 1.3);

      BlockMetrics post_final = post_b0;
      for (int i = 0; i < 200; ++i) {
        quiet44.fill(in44_l, in44_r);
        post_final = run_block_at(clk, kBlockNs, ag, in44_l, in44_r, out44_l, out44_r);
      }
      CHECK(post_final.max_ratio_l > 2.5 && post_final.max_ratio_r > 2.5);
    }

    // 2. Simultaneous rate change + 3.5s pause when worker already published before returning block
    {
      FakeClockScope clk;
      DbAutogain settings;
      settings.setDefaults();
      settings.setResetAfterSilence(3);
      db::Manager::self().autogain_db = &settings;
      pw::Manager pm;
      Autogain ag("soe: ", &pm, PipelineType::output, "0");
      ag.rate = 48000U;
      ag.n_samples = 480U;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published(ag, 480U, pub0);

      std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
      std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
      StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
      StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

      for (int i = 0; i < 200; ++i) {
        quiet48.fill(in48_l, in48_r);
        run_block_at(clk, kBlockNs, ag, in48_l, in48_r, out48_l, out48_r);
      }

      const uint64_t pub_b = current_published_count();
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
      wait_reinit_published(ag, 441U, pub_b);

      // Returning block arrives after 3.5s gap directly on the already-published fresh meter
      quiet44.fill(in44_l, in44_r);
      const auto ret_b0 = run_block_at(clk, 3'500'000'000LL, ag, in44_l, in44_r, out44_l, out44_r);
      CHECK(ret_b0.max_ratio_l > 1.01 && ret_b0.max_ratio_l < 1.3);
      CHECK(ret_b0.max_ratio_r > 1.01 && ret_b0.max_ratio_r < 1.3);
    }

    // 3. Negative control: Rate change + SHORT pause (2.0s < 3.0s) MUST NOT arm correction
    {
      FakeClockScope clk;
      DbAutogain settings;
      settings.setDefaults();
      settings.setResetAfterSilence(3);
      db::Manager::self().autogain_db = &settings;
      pw::Manager pm;
      Autogain ag("soe: ", &pm, PipelineType::output, "0");
      ag.rate = 48000U;
      ag.n_samples = 480U;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published(ag, 480U, pub0);

      std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
      std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
      StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
      StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

      for (int i = 0; i < 200; ++i) {
        quiet48.fill(in48_l, in48_r);
        run_block_at(clk, kBlockNs, ag, in48_l, in48_r, out48_l, out48_r);
      }

      const uint64_t pub_b = current_published_count();
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
      wait_reinit_published(ag, 441U, pub_b);

      quiet44.fill(in44_l, in44_r);
      const auto ret_short = run_block_at(clk, 2'010'000'000LL, ag, in44_l, in44_r, out44_l, out44_r);
      CHECK(std::fabs(ret_short.max_ratio_l - cold_b0_l) < 1e-4);
      CHECK(std::fabs(ret_short.max_ratio_r - cold_b0_r) < 1e-4);
    }

    // 4. Mixed silence (2.0s) + rate change + exact 1.0s gap (qualifying) vs 0.99s gap (not qualifying)
    for (const bool qualifying : {false, true}) {
      FakeClockScope clk;
      DbAutogain settings;
      settings.setDefaults();
      settings.setResetAfterSilence(3);
      db::Manager::self().autogain_db = &settings;
      pw::Manager pm;
      Autogain ag("soe: ", &pm, PipelineType::output, "0");
      ag.rate = 48000U;
      ag.n_samples = 480U;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published(ag, 480U, pub0);

      std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
      std::vector<float> z48_l(480, 0.0F), z48_r(480, 0.0F);
      std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
      StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
      StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

      for (int i = 0; i < 200; ++i) {
        quiet48.fill(in48_l, in48_r);
        run_block_at(clk, kBlockNs, ag, in48_l, in48_r, out48_l, out48_r);
      }
      for (int i = 0; i < 200; ++i) {
        run_block_at(clk, kBlockNs, ag, z48_l, z48_r, out48_l, out48_r);
      }

      const uint64_t pub_b = current_published_count();
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
      wait_reinit_published(ag, 441U, pub_b);

      // 2.00s silence + (1010ms - 10ms = 1.00s) => 3.00s (qualifying) vs (1000ms - 10ms = 0.99s) => 2.99s (below)
      const int64_t spacing = qualifying ? 1'010'000'000LL : 1'000'000'000LL;
      quiet44.fill(in44_l, in44_r);
      const auto ret = run_block_at(clk, spacing, ag, in44_l, in44_r, out44_l, out44_r);
      if (qualifying) {
        CHECK(ret.max_ratio_l > 1.01 && ret.max_ratio_l < 1.3);
        CHECK(ret.max_ratio_r > 1.01 && ret.max_ratio_r < 1.3);
      } else {
        CHECK(std::fabs(ret.max_ratio_l - cold_b0_l) < 1e-4);
        CHECK(std::fabs(ret.max_ratio_r - cold_b0_r) < 1e-4);
      }
    }

    // 5. Independent controls: 0/6/0 (cap only) and 3/0/0 (minimum only) ignore 3.5s pause
    {
      const double max_six_db = std::pow(10.0, 6.0 / 20.0);

      // 0/6/0: cap only
      {
        FakeClockScope clk;
        DbAutogain settings;
        settings.setDefaults();
        settings.setEnableMaximumGain(true);
        settings.setMaximumGain(6.0);
        db::Manager::self().autogain_db = &settings;
        pw::Manager pm;
        Autogain ag("soe: ", &pm, PipelineType::output, "0");
        ag.rate = 48000U;
        ag.n_samples = 480U;
        const uint64_t pub0 = current_published_count();
        ag.setup();
        wait_reinit_published(ag, 480U, pub0);

        std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
        StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
        for (int i = 0; i < 200; ++i) {
          quiet.fill(in_l, in_r);
          const auto m = run_block_at(clk, kBlockNs, ag, in_l, in_r, out_l, out_r);
          CHECK(m.max_ratio_l <= max_six_db + 0.001 && m.max_ratio_r <= max_six_db + 0.001);
        }
        const uint64_t ent_before = current_init_entered();
        quiet.fill(in_l, in_r);
        const auto after_gap = run_block_at(clk, 3'500'000'000LL, ag, in_l, in_r, out_l, out_r);
        CHECK(current_init_entered() == ent_before);
        CHECK(after_gap.max_ratio_l > 1.9 && after_gap.max_ratio_l <= max_six_db + 0.001);
      }

      // 3/0/0: minimum history only (uncapped boost after 3.0s, no silence reset)
      {
        FakeClockScope clk;
        DbAutogain settings;
        settings.setDefaults();
        settings.setMinimumHistory(3);
        db::Manager::self().autogain_db = &settings;
        pw::Manager pm;
        Autogain ag("soe: ", &pm, PipelineType::output, "0");
        ag.rate = 48000U;
        ag.n_samples = 480U;
        const uint64_t pub0 = current_published_count();
        ag.setup();
        wait_reinit_published(ag, 480U, pub0);

        std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
        StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
        for (int i = 0; i < 300; ++i) {
          quiet.fill(in_l, in_r);
          const auto m = run_block_at(clk, kBlockNs, ag, in_l, in_r, out_l, out_r);
          CHECK(!m.any_boost);
        }
        BlockMetrics warmed{};
        for (int i = 0; i < 200; ++i) {
          quiet.fill(in_l, in_r);
          warmed = run_block_at(clk, kBlockNs, ag, in_l, in_r, out_l, out_r);
        }
        CHECK(warmed.max_ratio_l > 2.5 && warmed.max_ratio_r > 2.5);

        const uint64_t ent_before = current_init_entered();
        quiet.fill(in_l, in_r);
        const auto after_gap = run_block_at(clk, 3'500'000'000LL, ag, in_l, in_r, out_l, out_r);
        CHECK(current_init_entered() == ent_before);
        CHECK(after_gap.max_ratio_l > 2.5 && after_gap.max_ratio_r > 2.5);
      }
    }
  }
#endif
}

void test_all_off_manual_reset_preserves_prev_gain_vs_guard_363() {
  // All OFF (0/0/0) after boost preserves legacy prev_gain seed across resetHistory()
  {
    DbAutogain settings;
    settings.setDefaults();
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }
    const uint64_t pub1 = current_published_count();
    ag.resetHistory();
    CHECK(std::fabs(ag.getOutputGainLevel()) <= 0.001F);
    wait_reinit_published(ag, 480U, pub1);
    quiet.fill(in_l, in_r);
    const auto post = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(post.max_ratio_l > 4.5 && post.max_ratio_r > 4.5);
  }

  // All OFF (0/0/0) after attenuation preserves legacy prev_gain seed across resetHistory()
  {
    DbAutogain settings;
    settings.setDefaults();
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    StereoSine loud{48000.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5), 0.7};
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 200; ++i) {
      loud.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }
    const uint64_t pub1 = current_published_count();
    ag.resetHistory();
    CHECK(std::fabs(ag.getOutputGainLevel()) <= 0.001F);
    wait_reinit_published(ag, 480U, pub1);
    quiet.fill(in_l, in_r);
    const auto post = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(post.max_ratio_l < 1.3 && post.max_ratio_r < 1.3);
  }

  // 3/6/3 manual reset clears boost and enforces full 3.0s hold (300 blocks)
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 450; ++i) {
      quiet.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }
    const uint64_t pub1 = current_published_count();
    ag.resetHistory();
    wait_reinit_published(ag, 480U, pub1);
    for (int i = 0; i < 300; ++i) {
      quiet.fill(in_l, in_r);
      const auto m = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(!m.any_boost);
    }
    quiet.fill(in_l, in_r);
    const auto b301 = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01);
  }
}

void test_concurrent_reset_format_clear_and_shutdown_windows() {
  const double max_six_db = std::pow(10.0, 6.0 / 20.0);

  // Pre-setup resetHistory() and clear_data() must be safe when rate == 0 / n_samples == 0
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.resetHistory();
    ag.clear_data();
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);
  }

  // Concurrent audio-thread format changes + process() vs GUI-thread resetHistory() / clear_data() / settings
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");

    std::atomic<bool> stop_gui{false};
    std::atomic<bool> audio_failed{false};

    std::thread gui_thread([&] {
      int iter = 0;
      while (!stop_gui.load(std::memory_order_acquire)) {
        ag.resetHistory();
        if ((iter % 3) == 0) {
          ag.clear_data();
        }
        settings.setMaximumHistory(10 + (iter % 10));
        settings.setEnableMaximumGain(true);
        settings.setMaximumGain(6.0);
        settings.setMinimumHistory((iter % 2) == 0 ? 3 : 0);
        settings.setResetAfterSilence(3);
        ++iter;
        std::this_thread::yield();
      }
    });

    struct Format {
      uint rate;
      uint n_samples;
    };
    const Format formats[] = {{48000U, 480U}, {44100U, 441U}, {48000U, 960U}, {44100U, 512U}};
    for (int round = 0; round < 120; ++round) {
      const auto& fmt = formats[round % 4];
      // Simulate PluginBase::on_process() writing base rate/n_samples on audio thread outside data_mutex
      ag.rate = fmt.rate;
      ag.n_samples = fmt.n_samples;
      ag.setup();

      std::vector<float> in_l(fmt.n_samples), in_r(fmt.n_samples), out_l(fmt.n_samples), out_r(fmt.n_samples);
      StereoSine quiet{static_cast<double>(fmt.rate), 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
      for (int b = 0; b < 4; ++b) {
        quiet.fill(in_l, in_r);
        const auto m = run_block(ag, in_l, in_r, out_l, out_r);
        if (!m.all_finite || m.max_ratio_l > max_six_db + 0.01 || m.max_ratio_r > max_six_db + 0.01) {
          audio_failed.store(true, std::memory_order_release);
        }
      }
    }

    stop_gui.store(true, std::memory_order_release);
    gui_thread.join();
    CHECK(!audio_failed.load(std::memory_order_acquire));

    // Settle on a distinct rate (96 kHz -> 48 kHz) so any in-flight 44.1 kHz build from the final
    // contention round cannot satisfy the publication barrier, then verify clean measurement.
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    const uint64_t pub_settle = current_published_count();
    ag.rate = 96000U;
    ag.n_samples = 960U;
    ag.setup();
    wait_reinit_published_for_rate(ag, 960U, 96000UL, pub_settle);

    const uint64_t pub_final = current_published_count();
    ag.rate = 48000U;
    ag.n_samples = 480U;
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub_final);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 60; ++i) {
      quiet.fill(in_l, in_r);
      const auto m = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(m.all_finite);
    }
    CHECK(ag.getRelativeLevel() > -60.0F && ag.getRelativeLevel() < -20.0F);
  }

  // Repeated teardown/shutdown windows: immediate destruction & destruction mid-reinit
  for (int i = 0; i < 40; ++i) {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");

    if ((i % 4) != 0) {
      ag.rate = (i % 2 == 0) ? 48000U : 44100U;
      ag.n_samples = (i % 2 == 0) ? 480U : 441U;
      ag.setup();
      if ((i % 3) == 0) {
        ag.resetHistory();
        ag.rate = 48000U;
        ag.n_samples = 960U;
        ag.setup();
      }
      std::vector<float> in_l(ag.n_samples, 0.01F), in_r(ag.n_samples, 0.01F), out_l(ag.n_samples), out_r(ag.n_samples);
      const auto m = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(m.all_finite);
    }
    // Destroy immediately (including while reinit_worker is actively building or waiting)
  }
}

#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
void record_qa2_check(int& failures, const char* name, bool cond, const std::string& detail) {
  std::cout << (cond ? "[QA2 PASS] " : "[QA2 FAIL] ") << name << " :: " << detail << '\n';
  if (!cond) {
    ++failures;
  }
}

void test_qa2_case_a_mixed_quantum_residual_gap(int& failures) {
  constexpr int64_t kBlock10msNs = 10'000'000LL;
  const double max_six_db = std::pow(10.0, 6.0 / 20.0);

  for (const int spacing_ms : {29, 30, 31}) {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in480_l(480), in480_r(480), out480_l(480), out480_r(480);
    std::vector<float> z480_l(480, 0.0F), z480_r(480, 0.0F);
    std::vector<float> z960_l(960, 0.0F), z960_r(960, 0.0F), out960_l(960), out960_r(960);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    BlockMetrics warmed{};
    for (int i = 0; i < 450; ++i) {
      quiet.fill(in480_l, in480_r);
      warmed = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    }

    const uint64_t init_before_sil = current_init_entered();
    const uint64_t pub_before_sil = current_published_count();

    // 297 silent 480-frame callbacks (2970 ms) + 1 silent 960-frame callback (20 ms) => 2990 ms silence.
    for (int i = 0; i < 297; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
    }
    ag.n_samples = 960U;
    ag.setup();
    run_block_at(clk, kBlock10msNs, ag, z960_l, z960_r, out960_l, out960_r);

    const uint64_t init_after_sil = current_init_entered();
    const uint64_t pub_after_sil = current_published_count();

    const float mom_before = ag.getMomentaryLevel();
    const float st_before = ag.getShorttermLevel();
    const float int_before = ag.getIntegratedLevel();

    // Switch back to 480 frames; audible return starts 29/30/31 ms after last start (9/10/11 ms missing).
    ag.n_samples = 480U;
    ag.setup();
    const uint64_t init_before_ret = current_init_entered();
    const uint64_t pub_before_ret = current_published_count();
    quiet.fill(in480_l, in480_r);
    const auto ret = run_block_at(
        clk, static_cast<int64_t>(spacing_ms) * 1'000'000LL, ag, in480_l, in480_r, out480_l, out480_r);
    const float ret_db = ag.getOutputGainLevel();
    const float mom_after = ag.getMomentaryLevel();
    const float st_after = ag.getShorttermLevel();
    const float int_after = ag.getIntegratedLevel();

    const bool expect_reset = (spacing_ms >= 30);
    const bool ret_unity =
        !ret.any_boost && ret.max_ratio_l <= 1.0001 && ret.max_ratio_r <= 1.0001 && ret_db <= 0.001F;
    const bool ebu_unchanged = (mom_after == mom_before) && (st_after == st_before) && (int_after == int_before);

    uint64_t ret_init_delta = current_init_entered() - init_before_ret;
    uint64_t ret_pub_delta = current_published_count() - pub_before_ret;
    uint64_t second_inits = 0;
    uint64_t second_pubs = 0;
    int hold_checked = 0;
    bool any_hold_boost = false;
    double hold_max_l = 0.0;
    double hold_max_r = 0.0;
    BlockMetrics b301{};
    BlockMetrics final_b{};

    if (expect_reset && ret_unity && ebu_unchanged) {
      wait_reinit_published_for_rate(ag, 480U, 48000UL, pub_before_ret);
      ret_init_delta = current_init_entered() - init_before_ret;
      ret_pub_delta = current_published_count() - pub_before_ret;

      // Once-only check: 350 continuous silent callbacks after reset must not trigger another reset.
      const uint64_t init_before_once = current_init_entered();
      const uint64_t pub_before_once = current_published_count();
      for (int i = 0; i < 350; ++i) {
        run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
      }
      second_inits = current_init_entered() - init_before_once;
      second_pubs = current_published_count() - pub_before_once;

      // Renewed 300-block hold, then block 301 boosts and ramps up to <= +6 dB.
      for (int i = 0; i < 300; ++i) {
        quiet.fill(in480_l, in480_r);
        const auto m = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
        ++hold_checked;
        hold_max_l = std::max(hold_max_l, m.max_ratio_l);
        hold_max_r = std::max(hold_max_r, m.max_ratio_r);
        if (m.any_boost || m.max_ratio_l > 1.0001 || m.max_ratio_r > 1.0001) {
          any_hold_boost = true;
        }
      }
      quiet.fill(in480_l, in480_r);
      b301 = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
      final_b = b301;
      for (int i = 0; i < 150; ++i) {
        quiet.fill(in480_l, in480_r);
        final_b = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
      }
    }

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "spacing_ms=" << spacing_ms << " missing_ms=" << (spacing_ms - 20)
           << " warmed(L=" << warmed.max_ratio_l << ",R=" << warmed.max_ratio_r << ")"
           << " sil_inits=" << (init_after_sil - init_before_sil) << " sil_pubs=" << (pub_after_sil - pub_before_sil)
           << " ret(inL=" << ret.peak_in_l << ",inR=" << ret.peak_in_r << ",L=" << ret.max_ratio_l
           << ",R=" << ret.max_ratio_r << ",db=" << ret_db << ")"
           << " ebu_before(M=" << mom_before << ",S=" << st_before << ",I=" << int_before << ")"
           << " ebu_after(M=" << mom_after << ",S=" << st_after << ",I=" << int_after << ")"
           << " ret_init_delta=" << ret_init_delta << " ret_pub_delta=" << ret_pub_delta
           << " second_resets(init=" << second_inits << ",pub=" << second_pubs << ")"
           << " hold300(checked=" << hold_checked << ",any_boost=" << any_hold_boost << ",maxL=" << hold_max_l
           << ",maxR=" << hold_max_r << ",b301L=" << b301.max_ratio_l << ",b301R=" << b301.max_ratio_r
           << ",finalL=" << final_b.max_ratio_l << ",finalR=" << final_b.max_ratio_r << ")";

    bool ok = false;
    if (!expect_reset) {
      ok = (warmed.max_ratio_l > 1.9 && warmed.max_ratio_r > 1.9) && (init_after_sil == init_before_sil) &&
           (pub_after_sil == pub_before_sil) && (ret_init_delta == 0) && (ret_pub_delta == 0) &&
           (ret.max_ratio_l > 1.9 && ret.max_ratio_r > 1.9) &&
           (ret.max_ratio_l <= max_six_db + 0.001 && ret.max_ratio_r <= max_six_db + 0.001) && (ret_db > 5.5F) &&
           (mom_after < -10.0F);
    } else {
      ok = (warmed.max_ratio_l > 1.9 && warmed.max_ratio_r > 1.9) && (init_after_sil == init_before_sil) &&
           (pub_after_sil == pub_before_sil) && ret_unity && ebu_unchanged && (ret_init_delta == 1) &&
           (ret_pub_delta == 1) && (second_inits == 0) && (second_pubs == 0) && (hold_checked == 300) &&
           !any_hold_boost && (b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01) &&
           (final_b.max_ratio_l > 1.9 && final_b.max_ratio_r > 1.9) &&
           (final_b.max_ratio_l <= max_six_db + 0.001 && final_b.max_ratio_r <= max_six_db + 0.001);
    }

    const std::string label = "qa2_case_a_mixed_quantum_spacing_" + std::to_string(spacing_ms) + "ms";
    record_qa2_check(failures, label.c_str(), ok, detail.str());
  }

  // Jitter control on mixed 480/960 silence: +0.5 ms positive jitter on every silent callback
  // (total 2990 ms silence + 0.5 ms residual < 3000 ms) must not accumulate or trigger false reset.
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in480_l(480), in480_r(480), out480_l(480), out480_r(480);
    std::vector<float> z480_l(480, 0.0F), z480_r(480, 0.0F);
    std::vector<float> z960_l(960, 0.0F), z960_r(960, 0.0F), out960_l(960), out960_r(960);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 450; ++i) {
      quiet.fill(in480_l, in480_r);
      run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    for (int i = 0; i < 297; ++i) {
      run_block_at(clk, 10'500'000LL, ag, z480_l, z480_r, out480_l, out480_r);
    }
    ag.n_samples = 960U;
    ag.setup();
    run_block_at(clk, 10'500'000LL, ag, z960_l, z960_r, out960_l, out960_r);

    ag.n_samples = 480U;
    ag.setup();
    quiet.fill(in480_l, in480_r);
    const auto ret = run_block_at(clk, 20'500'000LL, ag, in480_l, in480_r, out480_l, out480_r);
    const uint64_t init_delta = current_init_entered() - init_before;
    const uint64_t pub_delta = current_published_count() - pub_before;

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "ret(L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r
           << ",db=" << ag.getOutputGainLevel() << ",M=" << ag.getMomentaryLevel() << ")"
           << " init_delta=" << init_delta << " pub_delta=" << pub_delta;
    record_qa2_check(failures,
                     "qa2_case_a_mixed_quantum_jitter_control",
                     init_delta == 0 && pub_delta == 0 && ret.max_ratio_l > 1.9 && ret.max_ratio_r > 1.9 &&
                         ret.max_ratio_l <= max_six_db + 0.001 && ret.max_ratio_r <= max_six_db + 0.001,
                     detail.str());
  }
}

void test_qa2_case_b_rebuild_silence_and_clear_data(int& failures) {
  constexpr int64_t kBlock10msNs = 10'000'000LL;
  const double max_six_db = std::pow(10.0, 6.0 / 20.0);

  // Capture exact cold-meter baseline at 44.1 kHz / 441 samples (phase 0 quiet sine)
  double cold_b0_l = 0.0;
  double cold_b0_r = 0.0;
  double cold_in_l = 0.0;
  double cold_in_r = 0.0;
  float cold_db = 0.0F;
  float cold_mom = 0.0F;
  float cold_st = 0.0F;
  float cold_loud = 0.0F;
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub0);

    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in44_l, in44_r);
    const auto m = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    cold_b0_l = m.max_ratio_l;
    cold_b0_r = m.max_ratio_r;
    cold_in_l = m.peak_in_l;
    cold_in_r = m.peak_in_r;
    cold_db = ag.getOutputGainLevel();
    cold_mom = ag.getMomentaryLevel();
    cold_st = ag.getShorttermLevel();
    cold_loud = ag.getLoudnessLevel();

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "in(L=" << cold_in_l << ",R=" << cold_in_r << ")"
           << " cold_b0(L=" << cold_b0_l << ",R=" << cold_b0_r << ",db=" << cold_db << ")"
           << " ebu(M=" << cold_mom << ",S=" << cold_st << ",L=" << cold_loud << ")";
    record_qa2_check(failures, "qa2_case_b_cold_baseline_44k", cold_b0_l > 1.5 && cold_b0_r > 1.5, detail.str());
  }

  struct CaseBObs {
    double ret_l = 0.0;
    double ret_r = 0.0;
    double in_l = 0.0;
    double in_r = 0.0;
    double final_l = 0.0;
    double final_r = 0.0;
    float ret_db = 0.0F;
    float mom = 0.0F;
    float st = 0.0F;
    float loud = 0.0F;
    uint64_t init_delta = 0;
    uint64_t pub_delta = 0;
    bool ok = false;
  };

  auto run_rebuild_zero_variant = [&](int silent_48k_blocks, bool hold_during_final_zero) -> CaseBObs {
    CaseBObs obs;
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(0);
    settings.setMaximumGain(0.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> z48_l(480, 0.0F), z48_r(480, 0.0F);
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    std::vector<float> z44_l(441, 0.0F), z44_r(441, 0.0F);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    BlockMetrics warmed{};
    for (int i = 0; i < 200; ++i) {
      quiet48.fill(in48_l, in48_r);
      warmed = run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
    }

    const uint64_t init_before_sil = current_init_entered();
    const uint64_t pub_before_sil = current_published_count();
    for (int i = 0; i < silent_48k_blocks; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z48_l, z48_r, out48_l, out48_r);
    }
    const bool no_early_reset =
        (current_init_entered() == init_before_sil) && (current_published_count() == pub_before_sil);

    const uint64_t init_before_rc = current_init_entered();
    const uint64_t pub_before_rc = current_published_count();
    bool pub_was_held = true;

    if (hold_during_final_zero) {
      set_hold_init(true);
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
      wait_init_entered(init_before_rc);
      pub_was_held = (current_published_count() == pub_before_rc);
      run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
      set_hold_init(false);
      wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_before_rc);
    } else {
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
      wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_before_rc);
      run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
    }

    // Identical quiet return at 44.1 kHz / 441 samples (phase 0) with no missing time
    quiet44.fill(in44_l, in44_r);
    const auto ret = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    obs.ret_l = ret.max_ratio_l;
    obs.ret_r = ret.max_ratio_r;
    obs.in_l = ret.peak_in_l;
    obs.in_r = ret.peak_in_r;
    obs.ret_db = ag.getOutputGainLevel();
    obs.mom = ag.getMomentaryLevel();
    obs.st = ag.getShorttermLevel();
    obs.loud = ag.getLoudnessLevel();
    obs.init_delta = current_init_entered() - init_before_rc;
    obs.pub_delta = current_published_count() - pub_before_rc;

    BlockMetrics fin = ret;
    for (int i = 0; i < 200; ++i) {
      quiet44.fill(in44_l, in44_r);
      fin = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    }
    obs.final_l = fin.max_ratio_l;
    obs.final_r = fin.max_ratio_r;

    const bool input_parity = (std::fabs(obs.in_l - cold_in_l) < 1e-6) && (std::fabs(obs.in_r - cold_in_r) < 1e-6);
    const bool ebu_display_ok = (std::fabs(obs.mom - cold_mom) < 1e-3F) && (std::fabs(obs.st - cold_st) < 1e-3F) &&
                                (std::fabs(obs.loud - cold_loud) < 1e-3F);
    const bool expect_correction = (silent_48k_blocks == 299);
    const bool first_gain_ok = expect_correction
                                   ? (obs.ret_l > 1.01 && obs.ret_l < 1.3 && obs.ret_r > 1.01 && obs.ret_r < 1.3)
                                   : (std::fabs(obs.ret_l - cold_b0_l) < 1e-4 &&
                                      std::fabs(obs.ret_r - cold_b0_r) < 1e-4);

    obs.ok = (warmed.max_ratio_l > 2.5 && warmed.max_ratio_r > 2.5) && no_early_reset && pub_was_held &&
             input_parity && ebu_display_ok && (obs.init_delta == 1) && (obs.pub_delta == 1) && first_gain_ok &&
             (obs.final_l > 2.5 && obs.final_r > 2.5);

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "zeros48k=" << silent_48k_blocks
           << " mode=" << (hold_during_final_zero ? "held_during_final_zero" : "published_before_final_zero")
           << " in(L=" << obs.in_l << ",R=" << obs.in_r << ")"
           << " ret(L=" << obs.ret_l << ",R=" << obs.ret_r << ",db=" << obs.ret_db << ")"
           << " cold_b0(L=" << cold_b0_l << ",R=" << cold_b0_r << ")"
           << " ebu(M=" << obs.mom << ",S=" << obs.st << ",L=" << obs.loud << ")"
           << " init_delta=" << obs.init_delta << " pub_delta=" << obs.pub_delta << " final(L=" << obs.final_l
           << ",R=" << obs.final_r << ")";

    const std::string label = "qa2_case_b_" + std::to_string(silent_48k_blocks) + "z_" +
                              (hold_during_final_zero ? "held" : "published");
    record_qa2_check(failures, label.c_str(), obs.ok, detail.str());
    return obs;
  };

  const auto obs_298_pub = run_rebuild_zero_variant(298, false);
  const auto obs_298_held = run_rebuild_zero_variant(298, true);
  const auto obs_299_pub = run_rebuild_zero_variant(299, false);
  const auto obs_299_held = run_rebuild_zero_variant(299, true);

  {
    const double diff_298_l = std::fabs(obs_298_held.ret_l - obs_298_pub.ret_l);
    const double diff_298_r = std::fabs(obs_298_held.ret_r - obs_298_pub.ret_r);
    const double diff_299_l = std::fabs(obs_299_held.ret_l - obs_299_pub.ret_l);
    const double diff_299_r = std::fabs(obs_299_held.ret_r - obs_299_pub.ret_r);
    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "298z_held_vs_pub(dL=" << diff_298_l << ",dR=" << diff_298_r
           << ") 299z_held_vs_pub(dL=" << diff_299_l << ",dR=" << diff_299_r << ",pubL=" << obs_299_pub.ret_l
           << ",heldL=" << obs_299_held.ret_l << ",pubR=" << obs_299_pub.ret_r << ",heldR=" << obs_299_held.ret_r
           << ")";
    record_qa2_check(failures,
                     "qa2_case_b_held_vs_published_parity",
                     diff_298_l < 1e-4 && diff_298_r < 1e-4 && diff_299_l < 1e-4 && diff_299_r < 1e-4 &&
                         obs_299_held.ret_l < 1.3 && obs_299_held.ret_r < 1.3,
                     detail.str());
  }

  // Pending clear_data() preserving qualifying events (3 positive cases)
  // 1. After qualifying 300-zero reset at 44.1 kHz with worker held
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 44100U;
    ag.n_samples = 441U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub0);

    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    std::vector<float> z44_l(441, 0.0F), z44_r(441, 0.0F);
    StereoSine warm44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    for (int i = 0; i < 200; ++i) {
      warm44.fill(in44_l, in44_r);
      run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    }
    for (int i = 0; i < 299; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    set_hold_init(true);
    run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
    wait_init_entered(init_before);
    const bool held_before_clear = (current_published_count() == pub_before);
    ag.clear_data();
    set_hold_init(false);
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_before);

    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    quiet44.fill(in44_l, in44_r);
    const auto ret = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    const uint64_t init_delta = current_init_entered() - init_before;
    const uint64_t pub_delta = current_published_count() - pub_before;

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "ret(inL=" << ret.peak_in_l << ",inR=" << ret.peak_in_r
           << ",L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r << ",db=" << ag.getOutputGainLevel() << ")"
           << " init_delta=" << init_delta << " pub_delta=" << pub_delta;
    record_qa2_check(failures,
                     "qa2_case_b_pending_clear_data_after_qualifying_300z",
                     held_before_clear && pub_delta == 1 && std::fabs(ret.peak_in_l - cold_in_l) < 1e-6 &&
                         std::fabs(ret.peak_in_r - cold_in_r) < 1e-6 && ret.max_ratio_l > 1.01 &&
                         ret.max_ratio_l < 1.3 && ret.max_ratio_r > 1.01 && ret.max_ratio_r < 1.3,
                     detail.str());
  }

  // 2 & 3. Pending clear_data() during 299z + rate switch 48k->44.1k (both after and before final 10ms zero)
  for (const bool clear_before_final_zero : {false, true}) {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> z48_l(480, 0.0F), z48_r(480, 0.0F);
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    std::vector<float> z44_l(441, 0.0F), z44_r(441, 0.0F);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 200; ++i) {
      quiet48.fill(in48_l, in48_r);
      run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
    }
    for (int i = 0; i < 299; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z48_l, z48_r, out48_l, out48_r);
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    set_hold_init(true);
    ag.rate = 44100U;
    ag.n_samples = 441U;
    ag.setup();
    wait_init_entered(init_before);
    if (clear_before_final_zero) {
      ag.clear_data();
      run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
    } else {
      run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
      ag.clear_data();
    }
    set_hold_init(false);
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_before);

    quiet44.fill(in44_l, in44_r);
    const auto ret = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    const uint64_t init_delta = current_init_entered() - init_before;
    const uint64_t pub_delta = current_published_count() - pub_before;

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "order=" << (clear_before_final_zero ? "clear_then_zero" : "zero_then_clear")
           << " ret(L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r << ",db=" << ag.getOutputGainLevel() << ")"
           << " init_delta=" << init_delta << " pub_delta=" << pub_delta;
    record_qa2_check(failures,
                     clear_before_final_zero ? "qa2_case_b_pending_clear_data_before_final_zero"
                                             : "qa2_case_b_pending_clear_data_after_final_zero",
                     pub_delta == 1 && ret.max_ratio_l > 1.01 && ret.max_ratio_l < 1.3 && ret.max_ratio_r > 1.01 &&
                         ret.max_ratio_r < 1.3,
                     detail.str());
  }

  // Negative controls for pending clear_data(): cold start, manual resetHistory(), format-only rate change
  // MUST NOT arm broad cold correction (must match cold_b0).
  for (const int mode : {0, 1, 2}) {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    if (mode == 1) {
      ag.rate = 44100U;
      ag.n_samples = 441U;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published_for_rate(ag, 441U, 44100UL, pub0);
      StereoSine warm44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
      for (int i = 0; i < 200; ++i) {
        warm44.fill(in44_l, in44_r);
        run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
      }
    } else if (mode == 2) {
      ag.rate = 48000U;
      ag.n_samples = 480U;
      const uint64_t pub0 = current_published_count();
      ag.setup();
      wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);
      for (int i = 0; i < 200; ++i) {
        quiet48.fill(in48_l, in48_r);
        run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
      }
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    set_hold_init(true);
    if (mode == 0) {
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
    } else if (mode == 1) {
      ag.resetHistory();
    } else {
      ag.rate = 44100U;
      ag.n_samples = 441U;
      ag.setup();
    }
    wait_init_entered(init_before);
    ag.clear_data();
    set_hold_init(false);
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_before);

    quiet44.fill(in44_l, in44_r);
    const auto ret = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    const uint64_t pub_delta = current_published_count() - pub_before;

    const char* name = (mode == 0)   ? "qa2_case_b_pending_clear_data_neg_cold"
                       : (mode == 1) ? "qa2_case_b_pending_clear_data_neg_manual"
                                     : "qa2_case_b_pending_clear_data_neg_format_only";
    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "ret(L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r
           << ") cold_b0(L=" << cold_b0_l << ",R=" << cold_b0_r << ") pub_delta=" << pub_delta;
    record_qa2_check(failures,
                     name,
                     pub_delta == 1 && std::fabs(ret.max_ratio_l - cold_b0_l) < 1e-4 &&
                         std::fabs(ret.max_ratio_r - cold_b0_r) < 1e-4,
                     detail.str());
  }

  // Nonzero pending block breaks continuous silence (no false positive correction)
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> z48_l(480, 0.0F), z48_r(480, 0.0F);
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    std::vector<float> z44_l(441, 0.0F), z44_r(441, 0.0F);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine pending_nz{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};
    StereoSine quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 200; ++i) {
      quiet48.fill(in48_l, in48_r);
      run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
    }
    for (int i = 0; i < 298; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z48_l, z48_r, out48_l, out48_r);
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    set_hold_init(true);
    ag.rate = 44100U;
    ag.n_samples = 441U;
    ag.setup();
    wait_init_entered(init_before);
    // Nonzero block breaks the 2.98s silence before 2 pending zero blocks arrive
    pending_nz.fill(in44_l, in44_r);
    run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
    run_block_at(clk, kBlock10msNs, ag, z44_l, z44_r, out44_l, out44_r);
    set_hold_init(false);
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_before);

    quiet44.fill(in44_l, in44_r);
    const auto ret = run_block_at(clk, kBlock10msNs, ag, in44_l, in44_r, out44_l, out44_r);
    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "ret(L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r
           << ") cold_b0(L=" << cold_b0_l << ",R=" << cold_b0_r << ")";
    record_qa2_check(failures,
                     "qa2_case_b_pending_nonzero_breaks_silence",
                     std::fabs(ret.max_ratio_l - cold_b0_l) < 1e-4 && std::fabs(ret.max_ratio_r - cold_b0_r) < 1e-4,
                     detail.str());
  }

  // No credit for pending audible history under 3/6/3 after qualifying silence reset
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in48_l(480), in48_r(480), out48_l(480), out48_r(480);
    std::vector<float> z48_l(480, 0.0F), z48_r(480, 0.0F);
    StereoSine quiet48{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 450; ++i) {
      quiet48.fill(in48_l, in48_r);
      run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
    }
    for (int i = 0; i < 299; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z48_l, z48_r, out48_l, out48_r);
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    set_hold_init(true);
    run_block_at(clk, kBlock10msNs, ag, z48_l, z48_r, out48_l, out48_r);
    wait_init_entered(init_before);
    // 50 pending audible blocks while !ebur128_ready must NOT reduce the 300-block renewed hold
    bool pending_boost = false;
    for (int i = 0; i < 50; ++i) {
      quiet48.fill(in48_l, in48_r);
      const auto m = run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
      if (m.any_boost || m.max_ratio_l > 1.0001 || m.max_ratio_r > 1.0001) {
        pending_boost = true;
      }
    }
    set_hold_init(false);
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub_before);

    bool hold_boost = false;
    for (int i = 0; i < 300; ++i) {
      quiet48.fill(in48_l, in48_r);
      const auto m = run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
      if (m.any_boost || m.max_ratio_l > 1.0001 || m.max_ratio_r > 1.0001) {
        hold_boost = true;
      }
    }
    quiet48.fill(in48_l, in48_r);
    const auto b301 = run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
    BlockMetrics fin = b301;
    for (int i = 0; i < 150; ++i) {
      quiet48.fill(in48_l, in48_r);
      fin = run_block_at(clk, kBlock10msNs, ag, in48_l, in48_r, out48_l, out48_r);
    }

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "pending_boost=" << pending_boost << " hold_boost=" << hold_boost
           << " b301(L=" << b301.max_ratio_l << ",R=" << b301.max_ratio_r << ")"
           << " final(L=" << fin.max_ratio_l << ",R=" << fin.max_ratio_r << ")";
    record_qa2_check(failures,
                     "qa2_case_b_no_pending_audible_credit",
                     !pending_boost && !hold_boost && b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01 &&
                         fin.max_ratio_l > 1.9 && fin.max_ratio_r > 1.9 && fin.max_ratio_l <= max_six_db + 0.001 &&
                         fin.max_ratio_r <= max_six_db + 0.001,
                     detail.str());
  }
}

void test_qa3_mixed_quantum_intervening_zero_gap(int& failures) {
  constexpr int64_t kBlock10msNs = 10'000'000LL;
  constexpr int64_t kBlock20msNs = 20'000'000LL;
  const double max_six_db = std::pow(10.0, 6.0 / 20.0);

  auto run_20to10_intervening_zero_case = [&](const char* variant_name, int pre_480, int post_480, int spacing_ms) {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in480_l(480), in480_r(480), out480_l(480), out480_r(480);
    std::vector<float> z480_l(480, 0.0F), z480_r(480, 0.0F);
    std::vector<float> z960_l(960, 0.0F), z960_r(960, 0.0F), out960_l(960), out960_r(960);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    BlockMetrics warmed{};
    for (int i = 0; i < 450; ++i) {
      quiet.fill(in480_l, in480_r);
      warmed = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    }

    const uint64_t init_before_sil = current_init_entered();
    const uint64_t pub_before_sil = current_published_count();

    for (int i = 0; i < pre_480; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
    }

    ag.n_samples = 960U;
    ag.setup();
    run_block_at(clk, kBlock10msNs, ag, z960_l, z960_r, out960_l, out960_r);

    ag.n_samples = 480U;
    ag.setup();

    bool no_early_reset = false;
    if (post_480 == 0) {
      no_early_reset = (current_init_entered() == init_before_sil) && (current_published_count() == pub_before_sil) &&
                       (ag.getOutputGainLevel() > 5.5F);
      run_block_at(clk, static_cast<int64_t>(spacing_ms) * 1'000'000LL, ag, z480_l, z480_r, out480_l, out480_r);
    } else {
      run_block_at(clk, static_cast<int64_t>(spacing_ms) * 1'000'000LL, ag, z480_l, z480_r, out480_l, out480_r);
      for (int i = 0; i < post_480 - 1; ++i) {
        run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
      }
      no_early_reset = (current_init_entered() == init_before_sil) && (current_published_count() == pub_before_sil) &&
                       (ag.getOutputGainLevel() > 5.5F);
      run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
    }

    const float sil_gain_db = ag.getOutputGainLevel();
    if (sil_gain_db <= 0.001F) {
      wait_reinit_published_for_rate(ag, 480U, 48000UL, pub_before_sil);
    }
    const uint64_t sil_init_delta = current_init_entered() - init_before_sil;
    const uint64_t sil_pub_delta = current_published_count() - pub_before_sil;

    // Audible return arrives 10 ms after the final silent 480-frame callback.
    const uint64_t init_before_ret = current_init_entered();
    const uint64_t pub_before_ret = current_published_count();
    quiet.fill(in480_l, in480_r);
    const auto ret = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    const float ret_db = ag.getOutputGainLevel();
    const uint64_t ret_init_delta = current_init_entered() - init_before_ret;
    const uint64_t ret_pub_delta = current_published_count() - pub_before_ret;

    const bool expect_reset = (spacing_ms >= 30);
    const bool ret_unity =
        ret.all_finite && (ret.peak_in_l > 0.01 && ret.peak_in_r > 0.01) && !ret.any_boost &&
        (ret.max_ratio_l <= 1.0001 && ret.max_ratio_r <= 1.0001) && (ret_db <= 0.001F);

    int hold_checked = 0;
    bool any_hold_boost = false;
    double hold_max_l = 0.0;
    double hold_max_r = 0.0;
    BlockMetrics b301{};
    BlockMetrics final_b{};
    bool recovery_within_cap = true;

    if (expect_reset && (sil_gain_db <= 0.001F) && (sil_init_delta == 1) && (sil_pub_delta == 1)) {
      // ret is block 1 of the 300-block (3.0 s) renewed hold; verify remaining 299 blocks stay at unity.
      hold_checked = 1;
      hold_max_l = ret.max_ratio_l;
      hold_max_r = ret.max_ratio_r;
      if (ret.any_boost || ret.max_ratio_l > 1.0001 || ret.max_ratio_r > 1.0001) {
        any_hold_boost = true;
      }
      for (int i = 0; i < 299; ++i) {
        quiet.fill(in480_l, in480_r);
        const auto m = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
        ++hold_checked;
        hold_max_l = std::max(hold_max_l, m.max_ratio_l);
        hold_max_r = std::max(hold_max_r, m.max_ratio_r);
        if (!m.all_finite || m.any_boost || m.max_ratio_l > 1.0001 || m.max_ratio_r > 1.0001) {
          any_hold_boost = true;
        }
      }
      quiet.fill(in480_l, in480_r);
      b301 = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
      final_b = b301;
      if (!b301.all_finite || b301.max_ratio_l > max_six_db + 0.001 || b301.max_ratio_r > max_six_db + 0.001) {
        recovery_within_cap = false;
      }
      for (int i = 0; i < 150; ++i) {
        quiet.fill(in480_l, in480_r);
        final_b = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
        if (!final_b.all_finite || final_b.max_ratio_l > max_six_db + 0.001 ||
            final_b.max_ratio_r > max_six_db + 0.001) {
          recovery_within_cap = false;
        }
      }
    }

    const int total_ms = (pre_480 + 1 + post_480) * 10 + 20 + (spacing_ms - 20);
    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "variant=" << variant_name << " pre480=" << pre_480
           << " post480=" << post_480 << " spacing_ms=" << spacing_ms << " missing_ms=" << (spacing_ms - 20)
           << " total_sil_ms=" << total_ms << " warmed(L=" << warmed.max_ratio_l << ",R=" << warmed.max_ratio_r << ")"
           << " no_early_reset=" << no_early_reset << " sil_gain_db=" << sil_gain_db
           << " sil_inits=" << sil_init_delta << " sil_pubs=" << sil_pub_delta
           << " ret(inL=" << ret.peak_in_l << ",inR=" << ret.peak_in_r << ",L=" << ret.max_ratio_l
           << ",R=" << ret.max_ratio_r << ",db=" << ret_db << ")"
           << " ret_init_delta=" << ret_init_delta << " ret_pub_delta=" << ret_pub_delta
           << " hold300(checked=" << hold_checked << ",any_boost=" << any_hold_boost << ",maxL=" << hold_max_l
           << ",maxR=" << hold_max_r << ",b301L=" << b301.max_ratio_l << ",b301R=" << b301.max_ratio_r
           << ",finalL=" << final_b.max_ratio_l << ",finalR=" << final_b.max_ratio_r
           << ",cap_ok=" << recovery_within_cap << ")";

    bool ok = false;
    if (!expect_reset) {
      ok = (warmed.max_ratio_l > 1.9 && warmed.max_ratio_r > 1.9) && no_early_reset && (sil_gain_db > 5.5F) &&
           (sil_init_delta == 0) && (sil_pub_delta == 0) && (ret_init_delta == 0) && (ret_pub_delta == 0) &&
           ret.all_finite && (ret.peak_in_l > 0.01 && ret.peak_in_r > 0.01) &&
           (ret.max_ratio_l > 1.9 && ret.max_ratio_r > 1.9) &&
           (ret.max_ratio_l <= max_six_db + 0.001 && ret.max_ratio_r <= max_six_db + 0.001) && (ret_db > 5.5F);
    } else {
      ok = (warmed.max_ratio_l > 1.9 && warmed.max_ratio_r > 1.9) && no_early_reset && (sil_gain_db <= 0.001F) &&
           (sil_init_delta == 1) && (sil_pub_delta == 1) && (ret_init_delta == 0) && (ret_pub_delta == 0) &&
           ret_unity && (hold_checked == 300) && !any_hold_boost &&
           (b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01) &&
           (final_b.max_ratio_l > 1.9 && final_b.max_ratio_r > 1.9) && recovery_within_cap;
    }

    const std::string label =
        std::string("qa3_20to10_intervening_zero_") + variant_name + "_" + std::to_string(spacing_ms) + "ms";
    record_qa2_check(failures, label.c_str(), ok, detail.str());
  };

  // Late gap (296 x 480 silent, 1 x 960 silent, 29/30/31 ms to silent 480, audible 10 ms later)
  for (const int spacing_ms : {29, 30, 31}) {
    run_20to10_intervening_zero_case("late", 296, 0, spacing_ms);
  }

  // Earlier gap (100 x 480 silent, 1 x 960 silent, 29/30/31 ms to silent 480, 196 x 480 silent, audible 10 ms later)
  for (const int spacing_ms : {29, 30, 31}) {
    run_20to10_intervening_zero_case("early", 100, 196, spacing_ms);
  }

  // Once-only control on 20->10 ms intervening-zero reset (30 ms spacing): 350 extra silent callbacks after reset
  // must not trigger a second reset, followed by full 300-block hold and recovery <= +6 dB.
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in480_l(480), in480_r(480), out480_l(480), out480_r(480);
    std::vector<float> z480_l(480, 0.0F), z480_r(480, 0.0F);
    std::vector<float> z960_l(960, 0.0F), z960_r(960, 0.0F), out960_l(960), out960_r(960);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 450; ++i) {
      quiet.fill(in480_l, in480_r);
      run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    }

    const uint64_t init_before_sil = current_init_entered();
    const uint64_t pub_before_sil = current_published_count();
    for (int i = 0; i < 296; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
    }
    ag.n_samples = 960U;
    ag.setup();
    run_block_at(clk, kBlock10msNs, ag, z960_l, z960_r, out960_l, out960_r);
    ag.n_samples = 480U;
    ag.setup();
    run_block_at(clk, 30'000'000LL, ag, z480_l, z480_r, out480_l, out480_r);

    const float sil_gain_db = ag.getOutputGainLevel();
    uint64_t sil_init_delta = current_init_entered() - init_before_sil;
    uint64_t sil_pub_delta = current_published_count() - pub_before_sil;
    uint64_t second_inits = 0;
    uint64_t second_pubs = 0;
    bool any_hold_boost = false;
    BlockMetrics b301{};
    BlockMetrics final_b{};

    if (sil_gain_db <= 0.001F) {
      wait_reinit_published_for_rate(ag, 480U, 48000UL, pub_before_sil);
      sil_init_delta = current_init_entered() - init_before_sil;
      sil_pub_delta = current_published_count() - pub_before_sil;

      const uint64_t init_before_once = current_init_entered();
      const uint64_t pub_before_once = current_published_count();
      for (int i = 0; i < 350; ++i) {
        run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
      }
      second_inits = current_init_entered() - init_before_once;
      second_pubs = current_published_count() - pub_before_once;

      for (int i = 0; i < 300; ++i) {
        quiet.fill(in480_l, in480_r);
        const auto m = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
        if (!m.all_finite || m.any_boost || m.max_ratio_l > 1.0001 || m.max_ratio_r > 1.0001) {
          any_hold_boost = true;
        }
      }
      quiet.fill(in480_l, in480_r);
      b301 = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
      final_b = b301;
      for (int i = 0; i < 150; ++i) {
        quiet.fill(in480_l, in480_r);
        final_b = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
      }
    }

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "sil_gain_db=" << sil_gain_db << " sil_inits=" << sil_init_delta
           << " sil_pubs=" << sil_pub_delta << " second_resets(init=" << second_inits << ",pub=" << second_pubs << ")"
           << " any_hold_boost=" << any_hold_boost << " b301(L=" << b301.max_ratio_l << ",R=" << b301.max_ratio_r
           << ") final(L=" << final_b.max_ratio_l << ",R=" << final_b.max_ratio_r << ")";
    record_qa2_check(failures,
                     "qa3_20to10_intervening_zero_once_only_30ms",
                     (sil_gain_db <= 0.001F) && (sil_init_delta == 1) && (sil_pub_delta == 1) && (second_inits == 0) &&
                         (second_pubs == 0) && !any_hold_boost && (b301.max_ratio_l > 1.01 && b301.max_ratio_r > 1.01) &&
                         (final_b.max_ratio_l > 1.9 && final_b.max_ratio_r > 1.9) &&
                         (final_b.max_ratio_l <= max_six_db + 0.001 && final_b.max_ratio_r <= max_six_db + 0.001),
                     detail.str());
  }

  // Jitter control on 20->10 ms intervening-zero sequence: +0.5 ms positive jitter on every silent callback
  // (total 2990 ms silence + sub-quantum jitter) must not accumulate or trigger false reset.
  {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in480_l(480), in480_r(480), out480_l(480), out480_r(480);
    std::vector<float> z480_l(480, 0.0F), z480_r(480, 0.0F);
    std::vector<float> z960_l(960, 0.0F), z960_r(960, 0.0F), out960_l(960), out960_r(960);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    for (int i = 0; i < 450; ++i) {
      quiet.fill(in480_l, in480_r);
      run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    }

    const uint64_t init_before = current_init_entered();
    const uint64_t pub_before = current_published_count();
    for (int i = 0; i < 296; ++i) {
      run_block_at(clk, 10'500'000LL, ag, z480_l, z480_r, out480_l, out480_r);
    }
    ag.n_samples = 960U;
    ag.setup();
    run_block_at(clk, 10'500'000LL, ag, z960_l, z960_r, out960_l, out960_r);
    ag.n_samples = 480U;
    ag.setup();
    run_block_at(clk, 20'500'000LL, ag, z480_l, z480_r, out480_l, out480_r);
    quiet.fill(in480_l, in480_r);
    const auto ret = run_block_at(clk, 10'500'000LL, ag, in480_l, in480_r, out480_l, out480_r);
    const uint64_t init_delta = current_init_entered() - init_before;
    const uint64_t pub_delta = current_published_count() - pub_before;

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "ret(L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r
           << ",db=" << ag.getOutputGainLevel() << ") init_delta=" << init_delta << " pub_delta=" << pub_delta;
    record_qa2_check(failures,
                     "qa3_20to10_intervening_zero_jitter_control",
                     init_delta == 0 && pub_delta == 0 && ret.max_ratio_l > 1.9 && ret.max_ratio_r > 1.9 &&
                         ret.max_ratio_l <= max_six_db + 0.001 && ret.max_ratio_r <= max_six_db + 0.001,
                     detail.str());
  }

  // Opposite quantum direction control (10->20 ms): 297 x 480 silent (2970 ms), switch to 960 (20 ms),
  // 19/20/21 ms from last 480 start to silent 960 (total 2999/3000/3001 ms), then audible 960 20 ms later.
  for (const int spacing_ms : {19, 20, 21}) {
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(6.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published_for_rate(ag, 480U, 48000UL, pub0);

    std::vector<float> in480_l(480), in480_r(480), out480_l(480), out480_r(480);
    std::vector<float> z480_l(480, 0.0F), z480_r(480, 0.0F);
    std::vector<float> in960_l(960), in960_r(960), out960_l(960), out960_r(960);
    std::vector<float> z960_l(960, 0.0F), z960_r(960, 0.0F);
    StereoSine quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5), 0.7};

    BlockMetrics warmed{};
    for (int i = 0; i < 450; ++i) {
      quiet.fill(in480_l, in480_r);
      warmed = run_block_at(clk, kBlock10msNs, ag, in480_l, in480_r, out480_l, out480_r);
    }

    const uint64_t init_before_sil = current_init_entered();
    const uint64_t pub_before_sil = current_published_count();
    for (int i = 0; i < 297; ++i) {
      run_block_at(clk, kBlock10msNs, ag, z480_l, z480_r, out480_l, out480_r);
    }
    const bool no_early_reset = (current_init_entered() == init_before_sil) &&
                                (current_published_count() == pub_before_sil) && (ag.getOutputGainLevel() > 5.5F);

    ag.n_samples = 960U;
    ag.setup();
    run_block_at(clk, static_cast<int64_t>(spacing_ms) * 1'000'000LL, ag, z960_l, z960_r, out960_l, out960_r);

    const float sil_gain_db = ag.getOutputGainLevel();
    if (sil_gain_db <= 0.001F) {
      wait_reinit_published_for_rate(ag, 960U, 48000UL, pub_before_sil);
    }
    const uint64_t sil_init_delta = current_init_entered() - init_before_sil;
    const uint64_t sil_pub_delta = current_published_count() - pub_before_sil;

    const uint64_t init_before_ret = current_init_entered();
    const uint64_t pub_before_ret = current_published_count();
    quiet.fill(in960_l, in960_r);
    const auto ret = run_block_at(clk, kBlock20msNs, ag, in960_l, in960_r, out960_l, out960_r);
    const float ret_db = ag.getOutputGainLevel();
    const uint64_t ret_init_delta = current_init_entered() - init_before_ret;
    const uint64_t ret_pub_delta = current_published_count() - pub_before_ret;

    const bool expect_reset = (spacing_ms >= 20);
    const bool ret_unity =
        ret.all_finite && (ret.peak_in_l > 0.01 && ret.peak_in_r > 0.01) && !ret.any_boost &&
        (ret.max_ratio_l <= 1.0001 && ret.max_ratio_r <= 1.0001) && (ret_db <= 0.001F);

    int hold_checked = 0;
    bool any_hold_boost = false;
    BlockMetrics b151{};
    BlockMetrics final_b{};
    if (expect_reset && (sil_gain_db <= 0.001F) && (sil_init_delta == 1) && (sil_pub_delta == 1)) {
      hold_checked = 1;
      if (ret.any_boost || ret.max_ratio_l > 1.0001 || ret.max_ratio_r > 1.0001) {
        any_hold_boost = true;
      }
      for (int i = 0; i < 149; ++i) {
        quiet.fill(in960_l, in960_r);
        const auto m = run_block_at(clk, kBlock20msNs, ag, in960_l, in960_r, out960_l, out960_r);
        ++hold_checked;
        if (!m.all_finite || m.any_boost || m.max_ratio_l > 1.0001 || m.max_ratio_r > 1.0001) {
          any_hold_boost = true;
        }
      }
      quiet.fill(in960_l, in960_r);
      b151 = run_block_at(clk, kBlock20msNs, ag, in960_l, in960_r, out960_l, out960_r);
      final_b = b151;
      for (int i = 0; i < 80; ++i) {
        quiet.fill(in960_l, in960_r);
        final_b = run_block_at(clk, kBlock20msNs, ag, in960_l, in960_r, out960_l, out960_r);
      }
    }

    std::ostringstream detail;
    detail << std::fixed << std::setprecision(6) << "spacing_ms=" << spacing_ms << " missing_ms=" << (spacing_ms - 10)
           << " total_sil_ms=" << (2970 + (spacing_ms - 10) + 20) << " no_early_reset=" << no_early_reset
           << " sil_gain_db=" << sil_gain_db << " sil_inits=" << sil_init_delta << " sil_pubs=" << sil_pub_delta
           << " ret(L=" << ret.max_ratio_l << ",R=" << ret.max_ratio_r << ",db=" << ret_db << ")"
           << " ret_init_delta=" << ret_init_delta << " ret_pub_delta=" << ret_pub_delta
           << " hold150(checked=" << hold_checked << ",any_boost=" << any_hold_boost << ",b151L=" << b151.max_ratio_l
           << ",b151R=" << b151.max_ratio_r << ",finalL=" << final_b.max_ratio_l << ",finalR=" << final_b.max_ratio_r
           << ")";

    bool ok = false;
    if (!expect_reset) {
      ok = (warmed.max_ratio_l > 1.9 && warmed.max_ratio_r > 1.9) && no_early_reset && (sil_gain_db > 5.5F) &&
           (sil_init_delta == 0) && (sil_pub_delta == 0) && (ret_init_delta == 0) && (ret_pub_delta == 0) &&
           (ret.max_ratio_l > 1.9 && ret.max_ratio_r > 1.9) &&
           (ret.max_ratio_l <= max_six_db + 0.001 && ret.max_ratio_r <= max_six_db + 0.001) && (ret_db > 5.5F);
    } else {
      ok = (warmed.max_ratio_l > 1.9 && warmed.max_ratio_r > 1.9) && no_early_reset && (sil_gain_db <= 0.001F) &&
           (sil_init_delta == 1) && (sil_pub_delta == 1) && (ret_init_delta == 0) && (ret_pub_delta == 0) &&
           ret_unity && (hold_checked == 150) && !any_hold_boost &&
           (b151.max_ratio_l > 1.01 && b151.max_ratio_r > 1.01) &&
           (final_b.max_ratio_l > 1.9 && final_b.max_ratio_r > 1.9) &&
           (final_b.max_ratio_l <= max_six_db + 0.001 && final_b.max_ratio_r <= max_six_db + 0.001);
    }

    const std::string label = "qa3_10to20_intervening_zero_" + std::to_string(spacing_ms) + "ms";
    record_qa2_check(failures, label.c_str(), ok, detail.str());
  }
}
#endif

void test_signed_maximum_gain_ceiling() {
  const double minus_3_db = db_to_amp(-3.0);
  const double plus_3_db = db_to_amp(3.0);
  const double minus_36_db = db_to_amp(-36.0);
  const double plus_36_db = db_to_amp(36.0);

  struct NonZeroStereoTone {
    double rate;
    double freq;
    double amp_l;
    double amp_r;
    double phase_l = 0.4;
    double phase_r = 1.1;
    uint64_t idx = 0;

    void fill(std::vector<float>& l, std::vector<float>& r) {
      for (size_t i = 0; i < l.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * freq * static_cast<double>(idx++) / rate;
        l[i] = static_cast<float>(amp_l * std::cos(phase + phase_l));
        r[i] = static_cast<float>(amp_r * std::cos(phase + phase_r));
      }
      // Guarantee sample 0 on both channels is strictly non-zero for first-sample assertions.
      if (std::fabs(l[0]) < static_cast<float>(amp_l * 0.25)) {
        l[0] = static_cast<float>(amp_l * 0.5);
      }
      if (std::fabs(r[0]) < static_cast<float>(amp_r * 0.25)) {
        r[0] = static_cast<float>(amp_r * 0.5);
      }
    }
  };

  auto check_all_samples_capped = [](const std::vector<float>& in_l,
                                     const std::vector<float>& in_r,
                                     const std::vector<float>& out_l,
                                     const std::vector<float>& out_r,
                                     double max_linear,
                                     double eps = 1e-4) {
    CHECK(!in_l.empty() && in_l.size() == in_r.size() && out_l.size() == in_l.size() && out_r.size() == in_r.size());
    CHECK(std::fabs(in_l[0]) > 1e-6F && std::fabs(in_r[0]) > 1e-6F);
    for (size_t i = 0; i < in_l.size(); ++i) {
      CHECK(std::isfinite(out_l[i]) && std::isfinite(out_r[i]));
      const double il = std::fabs(static_cast<double>(in_l[i]));
      const double ir = std::fabs(static_cast<double>(in_r[i]));
      const double ol = std::fabs(static_cast<double>(out_l[i]));
      const double or_ = std::fabs(static_cast<double>(out_r[i]));
      CHECK(ol <= il * (max_linear + eps) + 1e-7);
      CHECK(or_ <= ir * (max_linear + eps) + 1e-7);
    }
  };

  // 1. OFF default unchanged, and disabled flag preserves stored -3 / +3 without capping
  for (const double stored_db : {0.0, -3.0, 3.0}) {
    DbAutogain settings;
    settings.setDefaults();
    CHECK(!settings.enableMaximumGain());
    settings.setMaximumGain(stored_db);
    CHECK(!settings.enableMaximumGain());
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    BlockMetrics last{};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      last = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(last.all_finite);
    }
    CHECK(last.max_ratio_l > 3.5 && last.max_ratio_r > 3.5);
  }

  // 2. Enabled 0 dB blocks boosts on every sample of both channels while permitting attenuation
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(0.0);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      const auto m = run_block(ag, in_l, in_r, out_l, out_r);
      CHECK(m.all_finite && !m.any_boost);
      check_all_samples_capped(in_l, in_r, out_l, out_r, 1.0);
    }

    NonZeroStereoTone loud{48000.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5)};
    BlockMetrics atten{};
    for (int i = 0; i < 120; ++i) {
      loud.fill(in_l, in_r);
      atten = run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, 1.0);
    }
    CHECK(atten.max_ratio_l < 0.35 && atten.max_ratio_r < 0.35);
  }

  // 3. Enabled +3 dB caps boosts on both channels while permitting attenuation
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(3.0);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    BlockMetrics last{};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      last = run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, plus_3_db, 1e-3);
    }
    CHECK(last.max_ratio_l > 1.38 && last.max_ratio_r > 1.38);

    NonZeroStereoTone loud{48000.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5)};
    BlockMetrics atten{};
    for (int i = 0; i < 120; ++i) {
      loud.fill(in_l, in_r);
      atten = run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, plus_3_db, 1e-3);
    }
    CHECK(atten.max_ratio_l < 0.35 && atten.max_ratio_r < 0.35);
  }

  // 4. Enabled -3 dB caps BOTH channels from sample 0 on startup (held pending + ready, audible + sub-silence),
  //    warmup, silence reset, manual resetHistory, rate-change pending reinit, stronger attenuation, and bypass
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(-3.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    CHECK(ag.getOutputGainLevel() <= -2.99F);

    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t ent0 = current_init_entered();
    const uint64_t pub0 = current_published_count();
    set_hold_init(true);
    ag.setup();
    wait_init_entered(ent0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    std::vector<float> z_l(480, 0.0F), z_r(480, 0.0F);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    NonZeroStereoTone sub_silence{48000.0, 1000.0, db_to_amp(-80.0), db_to_amp(-82.0)};

    // Startup pending reinit (!ebur128_ready): first sample on both channels already capped at -3 dB
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
    CHECK(std::fabs(static_cast<double>(out_l[0]) / static_cast<double>(in_l[0]) - minus_3_db) < 1e-3);
    CHECK(std::fabs(static_cast<double>(out_r[0]) / static_cast<double>(in_r[0]) - minus_3_db) < 1e-3);

    set_hold_init(false);
    wait_reinit_published(ag, 480U, pub0);

    // Sub-silence input (-80 dBFS < -70 dB threshold) still capped at -3 dB from sample 0 on both channels
    sub_silence.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);

    // Full warmup (300 blocks) and post-warmup (150 blocks): every sample on both channels <= -3 dB
    for (int i = 0; i < 450; ++i) {
      quiet.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
    }
    CHECK(ag.getOutputGainLevel() <= -2.99F);

    // Continuous silence reset (300 zero blocks) -> pending + post-reinit returning block capped from sample 0
    const uint64_t pub_sil = current_published_count();
    for (int i = 0; i < 300; ++i) {
      run_block(ag, z_l, z_r, out_l, out_r);
    }
    wait_reinit_published(ag, 480U, pub_sil);
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
    CHECK(ag.getOutputGainLevel() <= -2.99F);

    // Manual resetHistory() with held reinit: pending and first ready block capped from sample 0
    const uint64_t ent_rst = current_init_entered();
    const uint64_t pub_rst = current_published_count();
    set_hold_init(true);
    ag.resetHistory();
    wait_init_entered(ent_rst);
    CHECK(ag.getOutputGainLevel() <= -2.99F);
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
    set_hold_init(false);
    wait_reinit_published(ag, 480U, pub_rst);
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);

    // Rate-change rebuild (48k -> 44.1k) while worker held + after publish: capped from sample 0
    std::vector<float> in44_l(441), in44_r(441), out44_l(441), out44_r(441);
    NonZeroStereoTone quiet44{44100.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    const uint64_t ent_rc = current_init_entered();
    const uint64_t pub_rc = current_published_count();
    set_hold_init(true);
    ag.rate = 44100U;
    ag.n_samples = 441U;
    ag.setup();
    wait_init_entered(ent_rc);
    quiet44.fill(in44_l, in44_r);
    run_block(ag, in44_l, in44_r, out44_l, out44_r);
    check_all_samples_capped(in44_l, in44_r, out44_l, out44_r, minus_3_db);
    set_hold_init(false);
    wait_reinit_published_for_rate(ag, 441U, 44100UL, pub_rc);
    quiet44.fill(in44_l, in44_r);
    run_block(ag, in44_l, in44_r, out44_l, out44_r);
    check_all_samples_capped(in44_l, in44_r, out44_l, out44_r, minus_3_db);

    // Bypass passes both channels unmodified even with enabled -3 dB; un-bypassing enforces -3 dB from sample 0
    ag.bypass = true;
    quiet44.fill(in44_l, in44_r);
    run_block(ag, in44_l, in44_r, out44_l, out44_r);
    for (size_t i = 0; i < in44_l.size(); ++i) {
      CHECK(out44_l[i] == in44_l[i] && out44_r[i] == in44_r[i]);
    }
    ag.bypass = false;
    quiet44.fill(in44_l, in44_r);
    run_block(ag, in44_l, in44_r, out44_l, out44_r);
    check_all_samples_capped(in44_l, in44_r, out44_l, out44_r, minus_3_db);

    // Stronger attenuation retained (loud -8 dBFS signal attenuates well below -3 dB)
    NonZeroStereoTone loud44{44100.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5)};
    BlockMetrics atten{};
    for (int i = 0; i < 120; ++i) {
      loud44.fill(in44_l, in44_r);
      atten = run_block(ag, in44_l, in44_r, out44_l, out44_r);
      check_all_samples_capped(in44_l, in44_r, out44_l, out44_r, minus_3_db);
    }
    CHECK(atten.max_ratio_l < 0.35 && atten.max_ratio_r < 0.35);
  }

  // 4b. Fixed outputGain (+3 dB) remains independent of automatic -3 dB ceiling (net ~0 dB)
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(-3.0);
    settings.setOutputGain(3.0);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    BlockMetrics net_unity{};
    for (int i = 0; i < 50; ++i) {
      quiet.fill(in_l, in_r);
      net_unity = run_block(ag, in_l, in_r, out_l, out_r);
    }
    CHECK(ag.getOutputGainLevel() <= -2.99F);
    CHECK(net_unity.max_ratio_l > 0.98 && net_unity.max_ratio_l < 1.02);
    CHECK(net_unity.max_ratio_r > 0.98 && net_unity.max_ratio_r < 1.02);
  }

  // 5. Tighter runtime changes & toggle (no smoothing overshoot on sample 0) + stronger attenuation preserved on enable
  {
    DbAutogain settings;
    settings.setDefaults();
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};

    // Warm up to > +10 dB boost while OFF
    BlockMetrics warmed{};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      warmed = run_block(ag, in_l, in_r, out_l, out_r);
    }
    CHECK(warmed.max_ratio_l > 3.5 && warmed.max_ratio_r > 3.5);

    // Setting maximumGain to -3.0 while still OFF must NOT cap
    settings.setMaximumGain(-3.0);
    quiet.fill(in_l, in_r);
    const auto still_off = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(still_off.max_ratio_l > 3.5 && still_off.max_ratio_r > 3.5);

    // Toggling enableMaximumGain ON -> immediate -3 dB cap on sample 0 with NO smoothing overshoot
    settings.setEnableMaximumGain(true);
    CHECK(ag.getOutputGainLevel() <= -2.99F);
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);

    // Tighter runtime change from +3 dB -> -3 dB: warm up at +3 dB then tighten to -3 dB
    settings.setMaximumGain(3.0);
    BlockMetrics at_plus3{};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      at_plus3 = run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, plus_3_db, 1e-3);
    }
    CHECK(at_plus3.max_ratio_l > 1.38 && at_plus3.max_ratio_r > 1.38);

    settings.setMaximumGain(-3.0);
    CHECK(ag.getOutputGainLevel() <= -2.99F);
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);

    // Toggle OFF preserves stored -3.0 value and restores uncapped boost
    settings.setEnableMaximumGain(false);
    CHECK(std::fabs(settings.maximumGain() - (-3.0)) < 1e-6);
    BlockMetrics reboosted{};
    for (int i = 0; i < 200; ++i) {
      quiet.fill(in_l, in_r);
      reboosted = run_block(ag, in_l, in_r, out_l, out_r);
    }
    CHECK(reboosted.max_ratio_l > 3.5 && reboosted.max_ratio_r > 3.5);

    // Toggle back ON re-applies stored -3.0 immediately from sample 0
    settings.setEnableMaximumGain(true);
    quiet.fill(in_l, in_r);
    run_block(ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);

    // Stronger attenuation retained when toggling OFF -> ON -3 dB while already at < -9 dB
    settings.setEnableMaximumGain(false);
    NonZeroStereoTone loud{48000.0, 1000.0, db_to_amp(-8.0), db_to_amp(-9.5)};
    for (int i = 0; i < 120; ++i) {
      loud.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
    }
    settings.setEnableMaximumGain(true);
    loud.fill(in_l, in_r);
    const auto retained_atten = run_block(ag, in_l, in_r, out_l, out_r);
    CHECK(retained_atten.max_ratio_l < 0.35 && retained_atten.max_ratio_r < 0.35);
  }

  // 6. Signed boundary values -36 dB and +36 dB
  {
    // -36 dB from first sample on both channels
    DbAutogain settings;
    settings.setDefaults();
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(-36.0);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    for (int i = 0; i < 30; ++i) {
      quiet.fill(in_l, in_r);
      run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, minus_36_db, 1e-5);
    }
    CHECK(ag.getOutputGainLevel() <= -35.99F);
  }

  // +36 dB caps very quiet signal (-65 dBFS, target -23 -> ~+42 dB requested, capped to +36 dB)
  {
    DbAutogain settings;
    settings.setDefaults();
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(36.0);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone very_quiet{48000.0, 1000.0, db_to_amp(-65.0), db_to_amp(-65.0)};
    BlockMetrics last{};
    for (int i = 0; i < 400; ++i) {
      very_quiet.fill(in_l, in_r);
      last = run_block(ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, plus_36_db, 0.05);
    }
    CHECK(last.max_ratio_l > 62.0 && last.max_ratio_r > 62.0);
  }

#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
  // 7. Callback gap reset under -3 dB caps returning block from sample 0 on both channels
  {
    constexpr int64_t kBlock10msNs = 10'000'000LL;
    FakeClockScope clk;
    DbAutogain settings;
    settings.setDefaults();
    settings.setMinimumHistory(3);
    settings.setEnableMaximumGain(true);
    settings.setMaximumGain(-3.0);
    settings.setResetAfterSilence(3);
    db::Manager::self().autogain_db = &settings;
    pw::Manager pm;
    Autogain ag("soe: ", &pm, PipelineType::output, "0");
    ag.rate = 48000U;
    ag.n_samples = 480U;
    const uint64_t pub0 = current_published_count();
    ag.setup();
    wait_reinit_published(ag, 480U, pub0);

    std::vector<float> in_l(480), in_r(480), out_l(480), out_r(480);
    NonZeroStereoTone quiet{48000.0, 1000.0, db_to_amp(-35.0), db_to_amp(-36.5)};
    for (int i = 0; i < 350; ++i) {
      quiet.fill(in_l, in_r);
      run_block_at(clk, kBlock10msNs, ag, in_l, in_r, out_l, out_r);
      check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
    }

    const uint64_t pub_gap = current_published_count();
    quiet.fill(in_l, in_r);
    run_block_at(clk, 3'500'000'000LL, ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
    wait_reinit_published(ag, 480U, pub_gap);

    quiet.fill(in_l, in_r);
    run_block_at(clk, kBlock10msNs, ag, in_l, in_r, out_l, out_r);
    check_all_samples_capped(in_l, in_r, out_l, out_r, minus_3_db);
  }
#endif
}

}  // namespace

extern "C" ebur128_state* __real_ebur128_init(unsigned int channels, unsigned long samplerate, int mode);
extern "C" ebur128_state* __wrap_ebur128_init(unsigned int channels, unsigned long samplerate, int mode) {
  {
    std::unique_lock<std::mutex> lk(g_wrap_mu);
    ++g_init_entered;
    g_wrap_cv.notify_all();
    g_wrap_cv.wait(lk, [] { return !g_hold_init; });
  }
  ebur128_state* st = __real_ebur128_init(channels, samplerate, mode);
  {
    std::scoped_lock<std::mutex> lk(g_wrap_mu);
    g_last_inited_state = st;
    g_last_state_max_hist_calls = 0;
  }
  return st;
}

extern "C" int __real_ebur128_set_max_history(ebur128_state* st, unsigned long max_history);
extern "C" int __wrap_ebur128_set_max_history(ebur128_state* st, unsigned long max_history) {
  const int rc = __real_ebur128_set_max_history(st, max_history);
  {
    std::scoped_lock<std::mutex> lk(g_wrap_mu);
    if (st != nullptr && st == g_last_inited_state) {
      ++g_last_state_max_hist_calls;
      if (g_last_state_max_hist_calls == 2) {
        ++g_published_count;
        g_last_published_rate = st->samplerate;
        g_wrap_cv.notify_all();
      }
    }
  }
  return rc;
}

#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
auto real_steady_clock_now() noexcept -> std::chrono::steady_clock::time_point
    asm("__real__ZNSt6chrono3_V212steady_clock3nowEv");
auto wrap_steady_clock_now() noexcept -> std::chrono::steady_clock::time_point
    asm("__wrap__ZNSt6chrono3_V212steady_clock3nowEv");

auto wrap_steady_clock_now() noexcept -> std::chrono::steady_clock::time_point {
  if (g_use_fake_clock.load(std::memory_order_acquire)) {
    return std::chrono::steady_clock::time_point(
        std::chrono::nanoseconds(g_fake_steady_ns.load(std::memory_order_relaxed)));
  }
  return real_steady_clock_now();
}
#endif

int main() {
  test_warmup_straddle_attenuation_cap_and_fixed_gain();
  test_rate_change_rebuild_clears_boost_preserves_atten_and_cap();
  test_negative_controls_and_qualifying_window_correction();
  test_all_off_manual_reset_preserves_prev_gain_vs_guard_363();
  test_concurrent_reset_format_clear_and_shutdown_windows();
#ifdef AUTOGAIN_DSP_WRAP_STEADY_CLOCK
  int qa2_failures = 0;
  test_qa2_case_a_mixed_quantum_residual_gap(qa2_failures);
  test_qa2_case_b_rebuild_silence_and_clear_data(qa2_failures);
  test_qa3_mixed_quantum_intervening_zero_gap(qa2_failures);
  std::cout << "QA2_TOTAL_FAILURES=" << qa2_failures << '\n';
  CHECK(qa2_failures == 0);
#endif
  test_signed_maximum_gain_ceiling();
  std::cout << "autogain dsp tests passed\n";
  return 0;
}
