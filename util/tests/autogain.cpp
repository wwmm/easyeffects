#include "autogain_guard.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {

void require(bool cond, const char* expr, int line) {
  if (!cond) {
    std::cerr << "FAIL util/tests/autogain.cpp:" << line << ": " << expr << '\n';
    std::exit(1);
  }
}

#define CHECK(expr) require((expr), #expr, __LINE__)

auto approx_equal(double a, double b, double eps = 1e-6) -> bool {
  return std::fabs(a - b) <= eps;
}

template <typename Guard>
auto call_limit(const Guard& g, double linear_gain, bool max_gain_enabled, double max_db) -> double {
  if constexpr (requires { g.limit(linear_gain, max_gain_enabled, max_db); }) {
    return g.limit(linear_gain, max_gain_enabled, max_db);
  } else {
    return g.limit(linear_gain, max_db);
  }
}

void test_plan_contract_and_attenuation() {
  AutogainGuard g;

  CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);

  const double block = 1024.0 / 48000.0;
  // 141 blocks cover [0, 3.008s): block 141 straddles 3.0s so NO boost is allowed yet
  for (int i = 0; i < 141; ++i) {
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
  }

  // Block 142 starts at 3.008s > 3.0s: boost is now allowed up to +6 dB
  CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));

  const double max_six_db = std::pow(10.0, 6.0 / 20.0);
  CHECK(call_limit(g, 4.0, true, 6.0) <= max_six_db + 1e-12);
  CHECK(approx_equal(call_limit(g, 4.0, true, 6.0), max_six_db));
  CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
  CHECK(call_limit(g, 1.5, true, 6.0) == 1.5);
}

void test_exact_warmup_and_gap_boundaries() {
  // Exact 3.0s warmup boundary with integer-divisor block (10 ms at 48 kHz = 480 samples)
  // Blocks 1..300 span [0.00s, 3.00s): every sample in block 300 is strictly before 3.00s -> NO boost.
  // Block 301 spans [3.00s, 3.01s): first block strictly at/after 3.00s -> boost allowed.
  {
    AutogainGuard g;
    const double block = 480.0 / 48000.0;  // 0.01s
    for (int i = 0; i < 300; ++i) {
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
      CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
      CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
    }
    // 301st block starts at exact 3.00s
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
  }

  // Single oversized block (>= 3.0s) still contains samples before 3.0s -> NO boost until next block
  {
    AutogainGuard g;
    CHECK(!g.advance(3.5, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
    CHECK(!g.advance(0.01, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
  }

  // Exact 3.0s callback-gap boundary: 2.999s must NOT reset; 3.000s MUST reset
  {
    AutogainGuard g;
    for (int i = 0; i < 61; ++i) {
      CHECK(!g.advance(0.05, 0.0, true, 3.0, 3.0));
    }
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);

    CHECK(!g.advance(0.05, 2.999, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);

    CHECK(g.advance(0.05, 3.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.4, true, 6.0) == 0.4);
  }

  // Non-finite inputs must not break state or allow unintended boost
  {
    AutogainGuard g;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(!g.advance(nan, inf, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, nan) == 0.5);
    CHECK(call_limit(g, 0.5, false, nan) == 0.5);
    CHECK(call_limit(g, 2.0, true, nan) == 1.0);
  }
}

void test_sample_rates_and_block_sizes() {
  struct Config {
    double rate;
    int block_size;
  };

  const Config configs[] = {
      {44100.0, 128},
      {44100.0, 512},
      {44100.0, 1024},
      {48000.0, 256},
      {48000.0, 480},
      {48000.0, 1024},
      {48000.0, 2048},
  };

  for (const auto& cfg : configs) {
    AutogainGuard g;
    const double block = static_cast<double>(cfg.block_size) / cfg.rate;
    double elapsed = 0.0;

    // Every block starting before 3.0s (including exact-ending or straddling 3.0s) must NOT boost
    while (elapsed < 3.0 - 1e-9) {
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
      elapsed += block;
      CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
      CHECK(call_limit(g, 0.4, true, 6.0) == 0.4);
    }

    // First block starting at or after 3.0s may boost
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
  }
}

void test_short_sound_silence_reset_once_and_short_pause() {
  AutogainGuard g;
  const double block = 0.05;  // 50 ms

  // Initial silence with no prior history must not trigger reset
  for (int i = 0; i < 80; ++i) {
    CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  }

  // Short 2.0s sound (< 3.0s) stays protected
  for (int i = 0; i < 40; ++i) {
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  }

  // Short pause (2.0s < 3.0s) does not reset and does not count as audible
  for (int i = 0; i < 40; ++i) {
    CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  }

  // Remaining 1.0s of audible sound (20 blocks -> [2.0s, 3.0s)) stays protected through block 20
  for (int i = 0; i < 20; ++i) {
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  }
  // Block starting at exact 3.0s audible total unlocks boost
  CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
  CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);

  // Short pause (2.5s < 3.0s) after warmup keeps boost allowed
  for (int i = 0; i < 50; ++i) {
    CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
  }
  CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);

  // Brief audible block resets silence counter
  CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));

  // Continuous silence >= 3.0s triggers reset EXACTLY once
  int reset_count = 0;
  for (int i = 0; i < 120; ++i) {
    if (g.advance(block, 0.0, false, 3.0, 3.0)) {
      ++reset_count;
      CHECK(i == 59);  // 60 * 0.05s = 3.0s
    }
  }
  CHECK(reset_count == 1);
  CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
}

void test_callback_gap_before_first_returning_block() {
  AutogainGuard g;
  const double block = 1024.0 / 48000.0;

  // Warm up past 3.0s
  for (int i = 0; i < 150; ++i) {
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
  }
  CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);

  // Callback gap >= 3.0s followed immediately by audible returning block:
  // must reset BEFORE the returning block and forbid boost on that block
  CHECK(g.advance(block, 3.0, true, 3.0, 3.0));
  CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);

  // Gap time must NOT be counted as audible time during warmup
  for (int i = 0; i < 90; ++i) {  // ~1.92s audible
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
  }
  CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
  CHECK(!g.advance(block, 2.0, true, 3.0, 3.0));  // 2.0s gap < 3.0s reset, must not push audible >= 3.0s
  CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);

  // Combined silence + gap reaching 3.0s must trigger reset before returning block
  for (int i = 0; i < 75; ++i) {  // ~1.6s silence
    CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
  }
  CHECK(g.advance(block, 1.5, true, 3.0, 3.0));
  CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
}

void test_advance_gap_before_ebu_and_exact_single_missing_block() {
  const double block = 0.01;  // 10 ms

  // 299 silent 10ms blocks (2.990s) + 10ms missing gap => exact 3.000s triggers pre-block gap reset
  {
    AutogainGuard g;
    for (int i = 0; i < 301; ++i) {
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    }
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);

    for (int i = 0; i < 299; ++i) {
      CHECK(!g.advance_gap(0.0, 3.0));
      CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
    }
    CHECK(g.advance_gap(0.01, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);

    // After pre-block gap reset, sub-threshold/silent blocks must NOT trigger a second reset
    for (int i = 0; i < 350; ++i) {
      CHECK(!g.advance_gap(0.0, 3.0));
      CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
    }

    // Renewed 300 audible 10ms blocks stay unboosted; block 301 boosts
    for (int i = 0; i < 300; ++i) {
      CHECK(!g.advance_gap(0.0, 3.0));
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
      CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    }
    CHECK(!g.advance_gap(0.0, 3.0));
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
  }

  // No double counting: 298 silent 10ms blocks (2.980s) + 10ms missing gap => 2.990s < 3.000s -> NO reset
  {
    AutogainGuard g;
    for (int i = 0; i < 301; ++i) {
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    }
    for (int i = 0; i < 298; ++i) {
      CHECK(!g.advance_gap(0.0, 3.0));
      CHECK(!g.advance(block, 0.0, false, 3.0, 3.0));
    }
    CHECK(!g.advance_gap(0.01, 3.0));
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
  }

  // Short gap during warmup retains history and is not counted as audible
  {
    AutogainGuard g;
    for (int i = 0; i < 150; ++i) {
      CHECK(!g.advance_gap(0.0, 3.0));
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
      CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    }
    CHECK(!g.advance_gap(2.0, 3.0));
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    for (int i = 0; i < 149; ++i) {
      CHECK(!g.advance_gap(0.0, 3.0));
      CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
      CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    }
    CHECK(!g.advance_gap(0.0, 3.0));
    CHECK(!g.advance(block, 0.0, true, 3.0, 3.0));
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
  }
}

void test_manual_reset_and_independent_opt_in_and_all_off() {
  // Manual reset
  {
    AutogainGuard g;
    for (int i = 0; i < 70; ++i) {
      CHECK(!g.advance(0.05, 0.0, true, 3.0, 3.0));
    }
    CHECK(call_limit(g, 2.0, true, 6.0) > 1.9);
    g.reset();
    CHECK(call_limit(g, 2.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
    // Silence after manual reset must not trigger spurious reset
    for (int i = 0; i < 80; ++i) {
      CHECK(!g.advance(0.05, 0.0, false, 3.0, 3.0));
    }
  }

  // All OFF (0 / disabled / 0) preserves baseline behavior
  {
    AutogainGuard g;
    CHECK(!g.advance(0.02, 0.0, true, 0.0, 0.0));
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
    CHECK(call_limit(g, 0.5, false, 0.0) == 0.5);
    CHECK(!g.advance(0.02, 10.0, false, 0.0, 0.0));
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
  }

  // Independent maximumGain only (0 / enabled 6 / 0)
  {
    AutogainGuard g;
    const double max_six_db = std::pow(10.0, 6.0 / 20.0);
    CHECK(!g.advance(0.02, 0.0, true, 0.0, 0.0));
    CHECK(approx_equal(call_limit(g, 4.0, true, 6.0), max_six_db));
    CHECK(!g.advance(0.02, 10.0, false, 0.0, 0.0));
    CHECK(approx_equal(call_limit(g, 4.0, true, 6.0), max_six_db));
  }

  // Independent minimumHistory only (3 / disabled / 0)
  {
    AutogainGuard g;
    for (int i = 0; i < 60; ++i) {
      CHECK(!g.advance(0.05, 0.0, true, 3.0, 0.0));
      CHECK(call_limit(g, 4.0, false, 0.0) == 1.0);
    }
    CHECK(!g.advance(0.05, 0.0, true, 3.0, 0.0));
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
    CHECK(!g.advance(0.05, 10.0, false, 3.0, 0.0));
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
  }

  // Independent resetAfterSilence only (0 / disabled / 3)
  {
    AutogainGuard g;
    CHECK(!g.advance(0.05, 0.0, true, 0.0, 3.0));
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
    CHECK(g.advance(0.05, 3.0, false, 0.0, 3.0));
    CHECK(!g.advance(0.05, 0.0, false, 0.0, 3.0));
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
  }

  // Settings change via sync_minimum
  {
    AutogainGuard g;
    g.sync_minimum(0.0);
    CHECK(approx_equal(call_limit(g, 4.0, true, 6.0), std::pow(10.0, 6.0 / 20.0)));
    g.sync_minimum(3.0);
    CHECK(call_limit(g, 4.0, true, 6.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 6.0) == 0.5);
  }
}

void test_signed_maximum_gain_ceiling() {
  const double minus_3_db = std::pow(10.0, -3.0 / 20.0);
  const double plus_3_db = std::pow(10.0, 3.0 / 20.0);
  const double minus_36_db = std::pow(10.0, -36.0 / 20.0);
  const double plus_36_db = std::pow(10.0, 36.0 / 20.0);

  // Disabled ceiling ignores stored negative, zero, and positive values
  {
    AutogainGuard g;
    g.sync_minimum(0.0);
    CHECK(call_limit(g, 4.0, false, -36.0) == 4.0);
    CHECK(call_limit(g, 4.0, false, -3.0) == 4.0);
    CHECK(call_limit(g, 4.0, false, 0.0) == 4.0);
    CHECK(call_limit(g, 4.0, false, 3.0) == 4.0);
    CHECK(call_limit(g, 4.0, false, 6.0) == 4.0);
    CHECK(call_limit(g, 4.0, false, 36.0) == 4.0);
    CHECK(call_limit(g, 1.0, false, -3.0) == 1.0);
    CHECK(call_limit(g, 0.5, false, -3.0) == 0.5);

    // Warmup still caps boosts to unity when disabled, without applying negative ceiling
    g.sync_minimum(3.0);
    CHECK(call_limit(g, 2.0, false, -3.0) == 1.0);
    CHECK(call_limit(g, 1.0, false, -3.0) == 1.0);
    CHECK(call_limit(g, 0.5, false, -3.0) == 0.5);
  }

  // Enabled 0 dB blocks all boosts while permitting unity and attenuation
  {
    AutogainGuard g;
    g.sync_minimum(0.0);
    CHECK(call_limit(g, 4.0, true, 0.0) == 1.0);
    CHECK(call_limit(g, 1.0001, true, 0.0) == 1.0);
    CHECK(call_limit(g, 1.0, true, 0.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 0.0) == 0.5);
    CHECK(call_limit(g, 0.1, true, 0.0) == 0.1);
  }

  // Enabled +3 dB caps boosts after warmup, respects warmup hold, and permits attenuation
  {
    AutogainGuard g;
    g.sync_minimum(3.0);
    CHECK(call_limit(g, 4.0, true, 3.0) == 1.0);
    CHECK(call_limit(g, 0.5, true, 3.0) == 0.5);

    for (int i = 0; i < 61; ++i) {
      CHECK(!g.advance(0.05, 0.0, true, 3.0, 0.0));
    }
    CHECK(approx_equal(call_limit(g, 4.0, true, 3.0), plus_3_db));
    CHECK(call_limit(g, 1.2, true, 3.0) == 1.2);
    CHECK(call_limit(g, 0.5, true, 3.0) == 0.5);
  }

  // Enabled -3 dB caps immediately on startup, warmup, post-warmup, manual reset, silence reset, and gap reset,
  // while retaining stronger attenuation
  {
    AutogainGuard g;
    // Initial state before first advance()
    CHECK(approx_equal(call_limit(g, 1.0, true, -3.0), minus_3_db));
    CHECK(approx_equal(call_limit(g, 2.0, true, -3.0), minus_3_db));
    CHECK(approx_equal(call_limit(g, 0.9, true, -3.0), minus_3_db));
    CHECK(call_limit(g, 0.5, true, -3.0) == 0.5);
    CHECK(call_limit(g, 0.25, true, -3.0) == 0.25);

    // During warmup (minimumHistory = 3s)
    for (int i = 0; i < 60; ++i) {
      CHECK(!g.advance(0.05, 0.0, true, 3.0, 3.0));
      CHECK(approx_equal(call_limit(g, 1.0, true, -3.0), minus_3_db));
      CHECK(approx_equal(call_limit(g, 2.0, true, -3.0), minus_3_db));
      CHECK(call_limit(g, 0.4, true, -3.0) == 0.4);
    }

    // After warmup
    CHECK(!g.advance(0.05, 0.0, true, 3.0, 3.0));
    CHECK(approx_equal(call_limit(g, 4.0, true, -3.0), minus_3_db));
    CHECK(approx_equal(call_limit(g, 1.0, true, -3.0), minus_3_db));
    CHECK(call_limit(g, 0.4, true, -3.0) == 0.4);

    // Gap reset
    CHECK(g.advance_gap(3.0, 3.0));
    CHECK(approx_equal(call_limit(g, 1.0, true, -3.0), minus_3_db));
    CHECK(call_limit(g, 0.4, true, -3.0) == 0.4);

    // Silence reset
    CHECK(!g.advance(0.05, 0.0, true, 0.0, 3.0));
    for (int i = 0; i < 59; ++i) {
      CHECK(!g.advance(0.05, 0.0, false, 0.0, 3.0));
    }
    CHECK(g.advance(0.05, 0.0, false, 0.0, 3.0));
    CHECK(approx_equal(call_limit(g, 1.0, true, -3.0), minus_3_db));
    CHECK(call_limit(g, 0.4, true, -3.0) == 0.4);

    // Manual reset
    g.reset();
    CHECK(approx_equal(call_limit(g, 1.0, true, -3.0), minus_3_db));
    CHECK(call_limit(g, 0.4, true, -3.0) == 0.4);
  }

  // Signed boundaries -36 dB and +36 dB
  {
    AutogainGuard g;
    g.sync_minimum(0.0);
    CHECK(approx_equal(call_limit(g, 1.0, true, -36.0), minus_36_db));
    CHECK(approx_equal(call_limit(g, 4.0, true, -36.0), minus_36_db));
    CHECK(call_limit(g, 0.01, true, -36.0) == 0.01);

    CHECK(approx_equal(call_limit(g, 100.0, true, 36.0), plus_36_db, 1e-4));
    CHECK(call_limit(g, 10.0, true, 36.0) == 10.0);
    CHECK(call_limit(g, 0.5, true, 36.0) == 0.5);
  }
}

}  // namespace

int main() {
  test_plan_contract_and_attenuation();
  test_exact_warmup_and_gap_boundaries();
  test_sample_rates_and_block_sizes();
  test_short_sound_silence_reset_once_and_short_pause();
  test_callback_gap_before_first_returning_block();
  test_advance_gap_before_ebu_and_exact_single_missing_block();
  test_manual_reset_and_independent_opt_in_and_all_off();
  test_signed_maximum_gain_ceiling();
  std::cout << "autogain guard tests passed\n";
  return 0;
}
