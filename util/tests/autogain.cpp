#include "autogain_guard.hpp"
#include <cassert>
#include <cmath>
#include <iostream>

namespace {

auto approx_equal(double a, double b, double eps = 1e-6) -> bool {
  return std::fabs(a - b) <= eps;
}

void test_plan_contract_and_attenuation() {
  AutogainGuard g;

  assert(g.limit(2.0, 6.0) == 1.0);
  assert(g.limit(0.5, 6.0) == 0.5);

  const double block = 1024.0 / 48000.0;
  for (int i = 0; i < 141; ++i) {
    assert(!g.advance(block, 0.0, true, 3.0, 3.0));
  }

  const double max_six_db = std::pow(10.0, 6.0 / 20.0);
  assert(g.limit(4.0, 6.0) <= max_six_db + 1e-12);
  assert(approx_equal(g.limit(4.0, 6.0), max_six_db));
  assert(g.limit(0.5, 6.0) == 0.5);
  assert(g.limit(1.5, 6.0) == 1.5);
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
      {48000.0, 1024},
      {48000.0, 2048},
  };

  for (const auto& cfg : configs) {
    AutogainGuard g;
    const double block = static_cast<double>(cfg.block_size) / cfg.rate;
    double elapsed = 0.0;

    while (elapsed + block < 3.0 - 1e-9) {
      assert(!g.advance(block, 0.0, true, 3.0, 3.0));
      elapsed += block;
      assert(g.limit(2.0, 6.0) == 1.0);
      assert(g.limit(0.4, 6.0) == 0.4);
    }

    assert(!g.advance(block, 0.0, true, 3.0, 3.0));
    assert(g.limit(2.0, 6.0) > 1.9);
  }
}

void test_short_sound_silence_reset_once_and_short_pause() {
  AutogainGuard g;
  const double block = 0.05;  // 50 ms

  // Initial silence with no prior history must not trigger reset
  for (int i = 0; i < 80; ++i) {
    assert(!g.advance(block, 0.0, false, 3.0, 3.0));
    assert(g.limit(2.0, 6.0) == 1.0);
  }

  // Short 2.0s sound (< 3.0s) stays protected
  for (int i = 0; i < 40; ++i) {
    assert(!g.advance(block, 0.0, true, 3.0, 3.0));
    assert(g.limit(2.0, 6.0) == 1.0);
  }

  // Short pause (2.0s < 3.0s) does not reset and does not count as audible
  for (int i = 0; i < 40; ++i) {
    assert(!g.advance(block, 0.0, false, 3.0, 3.0));
    assert(g.limit(2.0, 6.0) == 1.0);
  }

  // Remaining 1.0s of audible sound reaches 3.0s total
  for (int i = 0; i < 19; ++i) {
    assert(!g.advance(block, 0.0, true, 3.0, 3.0));
    assert(g.limit(2.0, 6.0) == 1.0);
  }
  assert(!g.advance(block, 0.0, true, 3.0, 3.0));
  assert(g.limit(2.0, 6.0) > 1.9);

  // Short pause (2.5s < 3.0s) after warmup keeps boost allowed
  for (int i = 0; i < 50; ++i) {
    assert(!g.advance(block, 0.0, false, 3.0, 3.0));
  }
  assert(g.limit(2.0, 6.0) > 1.9);

  // Brief audible block resets silence counter
  assert(!g.advance(block, 0.0, true, 3.0, 3.0));

  // Continuous silence >= 3.0s triggers reset EXACTLY once
  int reset_count = 0;
  for (int i = 0; i < 120; ++i) {
    if (g.advance(block, 0.0, false, 3.0, 3.0)) {
      ++reset_count;
      assert(i == 59);  // 60 * 0.05s = 3.0s
    }
  }
  assert(reset_count == 1);
  assert(g.limit(2.0, 6.0) == 1.0);
  assert(g.limit(0.5, 6.0) == 0.5);
}

void test_callback_gap_before_first_returning_block() {
  AutogainGuard g;
  const double block = 1024.0 / 48000.0;

  // Warm up past 3.0s
  for (int i = 0; i < 150; ++i) {
    assert(!g.advance(block, 0.0, true, 3.0, 3.0));
  }
  assert(g.limit(2.0, 6.0) > 1.9);

  // Callback gap >= 3.0s followed immediately by audible returning block:
  // must reset BEFORE the returning block and forbid boost on that block
  assert(g.advance(block, 3.0, true, 3.0, 3.0));
  assert(g.limit(2.0, 6.0) == 1.0);
  assert(g.limit(0.5, 6.0) == 0.5);

  // Gap time must NOT be counted as audible time during warmup
  for (int i = 0; i < 90; ++i) {  // ~1.92s audible
    assert(!g.advance(block, 0.0, true, 3.0, 3.0));
  }
  assert(g.limit(2.0, 6.0) == 1.0);
  assert(!g.advance(block, 2.0, true, 3.0, 3.0));  // 2.0s gap < 3.0s reset, must not push audible >= 3.0s
  assert(g.limit(2.0, 6.0) == 1.0);

  // Combined silence + gap reaching 3.0s must trigger reset before returning block
  for (int i = 0; i < 75; ++i) {  // ~1.6s silence
    assert(!g.advance(block, 0.0, false, 3.0, 3.0));
  }
  assert(g.advance(block, 1.5, true, 3.0, 3.0));
  assert(g.limit(2.0, 6.0) == 1.0);
}

void test_manual_reset_and_independent_opt_in_and_all_off() {
  // Manual reset
  {
    AutogainGuard g;
    for (int i = 0; i < 70; ++i) {
      assert(!g.advance(0.05, 0.0, true, 3.0, 3.0));
    }
    assert(g.limit(2.0, 6.0) > 1.9);
    g.reset();
    assert(g.limit(2.0, 6.0) == 1.0);
    assert(g.limit(0.5, 6.0) == 0.5);
    // Silence after manual reset must not trigger spurious reset
    for (int i = 0; i < 80; ++i) {
      assert(!g.advance(0.05, 0.0, false, 3.0, 3.0));
    }
  }

  // All OFF (0 / 0 / 0) preserves baseline behavior
  {
    AutogainGuard g;
    assert(!g.advance(0.02, 0.0, true, 0.0, 0.0));
    assert(g.limit(4.0, 0.0) == 4.0);
    assert(g.limit(0.5, 0.0) == 0.5);
    assert(!g.advance(0.02, 10.0, false, 0.0, 0.0));
    assert(g.limit(4.0, 0.0) == 4.0);
  }

  // Independent maximumGain only (0 / 6 / 0)
  {
    AutogainGuard g;
    const double max_six_db = std::pow(10.0, 6.0 / 20.0);
    assert(!g.advance(0.02, 0.0, true, 0.0, 0.0));
    assert(approx_equal(g.limit(4.0, 6.0), max_six_db));
    assert(!g.advance(0.02, 10.0, false, 0.0, 0.0));
    assert(approx_equal(g.limit(4.0, 6.0), max_six_db));
  }

  // Independent minimumHistory only (3 / 0 / 0)
  {
    AutogainGuard g;
    for (int i = 0; i < 59; ++i) {
      assert(!g.advance(0.05, 0.0, true, 3.0, 0.0));
      assert(g.limit(4.0, 0.0) == 1.0);
    }
    assert(!g.advance(0.05, 0.0, true, 3.0, 0.0));
    assert(g.limit(4.0, 0.0) == 4.0);
    assert(!g.advance(0.05, 10.0, false, 3.0, 0.0));
    assert(g.limit(4.0, 0.0) == 4.0);
  }

  // Independent resetAfterSilence only (0 / 0 / 3)
  {
    AutogainGuard g;
    assert(!g.advance(0.05, 0.0, true, 0.0, 3.0));
    assert(g.limit(4.0, 0.0) == 4.0);
    assert(g.advance(0.05, 3.0, false, 0.0, 3.0));
    assert(!g.advance(0.05, 0.0, false, 0.0, 3.0));
    assert(g.limit(4.0, 0.0) == 4.0);
  }

  // Settings change via sync_minimum
  {
    AutogainGuard g;
    g.sync_minimum(0.0);
    assert(approx_equal(g.limit(4.0, 6.0), std::pow(10.0, 6.0 / 20.0)));
    g.sync_minimum(3.0);
    assert(g.limit(4.0, 6.0) == 1.0);
    assert(g.limit(0.5, 6.0) == 0.5);
  }
}

}  // namespace

int main() {
  test_plan_contract_and_attenuation();
  test_sample_rates_and_block_sizes();
  test_short_sound_silence_reset_once_and_short_pause();
  test_callback_gap_before_first_returning_block();
  test_manual_reset_and_independent_opt_in_and_all_off();
  std::cout << "autogain guard tests passed\n";
  return 0;
}
