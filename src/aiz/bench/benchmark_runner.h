#pragma once

#include <aiz/bench/bench.h>

#include <exception>
#include <new>

namespace aiz::bench {

// A failure belongs to one measurement. Preserve earlier results and keep
// the rest of the queue runnable, including in the headless report.
inline BenchResult run(IBenchmark& test) {
  try {
    return test.run();
  } catch (const std::bad_alloc&) {
    return {false, "Insufficient memory for benchmark"};
  } catch (const std::exception& error) {
    return {false, error.what()};
  }
}

inline std::string reportResult(IBenchmark& test) {
  if (!test.isAvailable()) return "n/a";
  const auto result = run(test);
  return result.ok ? result.summary : "FAIL: " + result.summary;
}

// Create a distinct HTML file even if another export uses the same prefix.
std::optional<std::string> saveReport(const std::string& prefix, const std::string& contents);

}  // namespace aiz::bench
