#include "autogain.hpp"
#include <ebur128.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <numbers>
#include <span>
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
extern "C" std::chrono::steady_clock::time_point __real__ZNSt6chrono3_V212steady_clock3nowEv() noexcept;
extern "C" std::chrono::steady_clock::time_point __wrap__ZNSt6chrono3_V212steady_clock3nowEv() noexcept {
  if (g_use_fake_clock.load(std::memory_order_acquire)) {
    return std::chrono::steady_clock::time_point(
        std::chrono::nanoseconds(g_fake_steady_ns.load(std::memory_order_relaxed)));
  }
  return __real__ZNSt6chrono3_V212steady_clock3nowEv();
}
#endif

int main() {
  test_warmup_straddle_attenuation_cap_and_fixed_gain();
  test_rate_change_rebuild_clears_boost_preserves_atten_and_cap();
  test_negative_controls_and_qualifying_window_correction();
  test_all_off_manual_reset_preserves_prev_gain_vs_guard_363();
  test_concurrent_reset_format_clear_and_shutdown_windows();
  std::cout << "autogain dsp tests passed\n";
  return 0;
}
