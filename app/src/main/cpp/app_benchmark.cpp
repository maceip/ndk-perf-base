#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <thread>
#include <vector>

#include "benchmark/benchmark.h"
#include "digit_image.h"
#include "digit_network.h"
#include "hint_session.h"
#include "matmul.h"

namespace {

using Clock = std::chrono::steady_clock;
using std::chrono_literals::operator""ms;

void measure_matmul(benchmark::State& state, MatmulFn* multiply, size_t rows,
                    size_t inner, size_t cols) {
  const std::vector<float> a(rows * inner, 1.5f);
  const std::vector<float> b(inner * cols, 0.5f);
  std::vector<float> c(rows * cols);
  for (auto _ : state) {
    multiply(a.data(), b.data(), c.data(), rows, inner, cols);
    benchmark::DoNotOptimize(c.data());
    benchmark::ClobberMemory();
  }
  state.counters["FLOPS"] =
      benchmark::Counter(2.0 * static_cast<double>(rows * inner * cols),
                         benchmark::Counter::kIsIterationInvariantRate);
}

void BM_matmul(benchmark::State& state, MatmulFn* multiply) {
  const auto size = static_cast<size_t>(state.range(0));
  measure_matmul(state, multiply, size, size, size);
}

void BM_digit_layer(benchmark::State& state, MatmulFn* multiply) {
  measure_matmul(state, multiply, 1, state.range(0), state.range(1));
}

#define DIGIT_LAYERS Args({784, 128})->Args({128, 10})
BENCHMARK_CAPTURE(BM_digit_layer, best, matmul)->DIGIT_LAYERS;
BENCHMARK_CAPTURE(BM_digit_layer, portable, matmul_portable)->DIGIT_LAYERS;

#define MATMUL_SIZES Arg(8)->Arg(16)->Arg(32)->Arg(64)->Arg(256)
BENCHMARK_CAPTURE(BM_matmul, best, matmul)->MATMUL_SIZES;
BENCHMARK_CAPTURE(BM_matmul, portable, matmul_portable)->MATMUL_SIZES;
#if defined(__aarch64__)
BENCHMARK_CAPTURE(BM_matmul, neon, matmul_neon)->MATMUL_SIZES;
void BM_matmul_sme2(benchmark::State& state) {
  if (!cpu_has_sme2()) {
    state.SkipWithMessage("This CPU doesn't have SME2");
    return;
  }
  BM_matmul(state, matmul_sme2);
}
BENCHMARK(BM_matmul_sme2)->Name("BM_matmul/sme2")->MATMUL_SIZES;
#endif

// The two steps of recognizing a digit, with about as many segments as one has.
void BM_draw_digit_image(benchmark::State& state) {
  std::vector<Segment> strokes;
  for (int i = 0; i < 60; ++i) {
    const auto at = [](int step) {
      return static_cast<float>(step * step % 97);
    };
    strokes.push_back({at(i), at(i + 3), at(i + 1), at(i + 4)});
  }
  for (auto _ : state) {
    benchmark::DoNotOptimize(draw_digit_image(strokes));
  }
}
BENCHMARK(BM_draw_digit_image);

void BM_score_digit(benchmark::State& state) {
  const Segment stroke = {0.0f, 0.0f, 1.0f, 3.0f};
  const DigitImage image = draw_digit_image({&stroke, 1});
  for (auto _ : state) {
    benchmark::DoNotOptimize(score_digit(image));
  }
}
BENCHMARK(BM_score_digit);

// Does a fixed amount of work 120 times a second and sleeps in between, like a
// game's main thread. The time is what each frame's work took, not the sleep.
void BM_frame(benchmark::State& state, bool hinted) {
  constexpr auto kPeriod = std::chrono::nanoseconds(1'000'000'000 / 120);
  constexpr size_t kSize = 128;
  constexpr int kMultiplies = 12;
  const std::vector<float> a(kSize * kSize, 1.5f);
  const std::vector<float> b(kSize * kSize, 0.5f);
  std::vector<float> c(kSize * kSize);

  std::optional<HintSession> session;
  if (hinted) {
    session.emplace(2ms);
    if (!session->active()) {
      state.SkipWithMessage("This device has no hint sessions");
      return;
    }
  }

  std::vector<double> times;
  auto next_frame = Clock::now();
  for (auto _ : state) {
    std::this_thread::sleep_until(next_frame);
    const auto start = Clock::now();
    for (int i = 0; i < kMultiplies; ++i) {
      matmul_portable(a.data(), b.data(), c.data(), kSize, kSize, kSize);
      benchmark::ClobberMemory();
    }
    const auto elapsed = Clock::now() - start;
    if (session) session->report(elapsed);
    next_frame = std::max(next_frame + kPeriod, Clock::now());
    times.push_back(std::chrono::duration<double>(elapsed).count());
    state.SetIterationTime(times.back());
  }

  const auto p99 = times.begin() + static_cast<long>(times.size() * 99 / 100);
  std::nth_element(times.begin(), p99, times.end());
  state.counters["p99_ms"] = *p99 * 1000;
}
BENCHMARK_CAPTURE(BM_frame, plain, false)
    ->Iterations(600)
    ->UseManualTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK_CAPTURE(BM_frame, hinted, true)
    ->Iterations(600)
    ->UseManualTime()
    ->Unit(benchmark::kMillisecond);

}  // namespace
