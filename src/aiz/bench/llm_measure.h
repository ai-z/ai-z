#pragma once

#include "llm_suites.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace aiz::bench::llm {

using Clock = std::chrono::steady_clock;
inline double elapsed(Clock::time_point start) {
  return std::chrono::duration<double>(Clock::now() - start).count();
}

struct Sample {
  double seconds, spread, p95;

  std::string latency(std::string_view unit = "ms") const {
    std::ostringstream text;
    text << std::fixed << std::setprecision(2) << seconds * 1e3 << " " << unit;
    if (p95) text << ", p95 " << p95 * 1e6 << " us";
    text << ", spread " << std::setprecision(1) << spread << "%";
    return text.str();
  }
};

inline Sample summarize(std::vector<double> times) {
  if (times.empty() || !std::all_of(times.begin(), times.end(), [](double x) { return x > 0 && std::isfinite(x); }))
    throw std::runtime_error("Invalid LLM timing");
  std::sort(times.begin(), times.end());
  const auto mid = times[times.size() / 2];
  return {mid, (times.back() - times.front()) / mid * 100,
          times.size() >= 100 ? times[(95 * times.size() - 1) / 100] : 0};
}

template<class Pass, class Reset, class Verify>
Sample measure(unsigned count, Pass pass, Reset reset, Verify verify) {
  std::vector<double> times(count);
  pass();  // Untimed warmup including lazy kernel creation.
  for (auto& seconds : times) {
    reset();
    const auto start = Clock::now();
    pass();
    seconds = elapsed(start);
    verify();
  }
  return summarize(std::move(times));
}

inline void requireNear(double value, double expected, double tolerance = 0) {
  if (!std::isfinite(value) || !std::isfinite(expected) ||
      std::abs(value - expected) > tolerance * (1 + std::abs(expected)))
    throw std::runtime_error("LLM verification failed, got " + std::to_string(value) +
                             ", expected " + std::to_string(expected));
}

// A pass must write its output itself. Leave reset and readback outside the clock.
struct Output {
  Device& gpu;
  std::vector<float> values;
  void* ptr;
  Output(Device& device, unsigned count)
      : gpu(device), values(count), ptr(device.allocate(count * sizeof(float))) {}
  void reset() {
    std::fill(values.begin(), values.end(), std::numeric_limits<float>::quiet_NaN());
    gpu.upload(ptr, values.data(), values.size() * sizeof(float));
  }
  void read() { gpu.read(values.data(), ptr, values.size() * sizeof(float)); }
};

inline void linear(Device& gpu, Projection p, void* a, void* b, void* out, unsigned rows = 1,
                   unsigned offset = 0, unsigned stride = 0) {
  gpu.launch("linear", p.cols * (rows == 1 ? 1 : rows / 8),
             {a, b, out, p.depth, p.cols, rows, static_cast<unsigned>(p.format), offset, stride ? stride : p.cols});
}

inline BenchResult result(BenchMetric metric, double rate, const std::string& work, const std::string& details) {
  if (!(rate > 0) || !std::isfinite(rate)) return {false, "Invalid LLM throughput"};
  std::ostringstream text;
  const auto first = details.find('\n');
  text << std::fixed << std::setprecision(2) << rate << " " << describe(metric).unit()
       << " (" << details.substr(0, first) << ") (" << work << ")";
  if (first != std::string::npos) text << details.substr(first);
  return {true, text.str(), rate, std::nullopt, false, work};
}

BenchResult streaming(Device& gpu, BenchMetric metric);
BenchResult decoder(Device& gpu, BenchMetric metric);

}  // namespace aiz::bench::llm
