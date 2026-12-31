#pragma once

#include <aiz/bench/bench.h>
#include <aiz/bench/report.h>

#include <cmath>
#include <ctime>
#include <exception>
#include <filesystem>
#include <new>
#include <utility>

namespace aiz::bench {

using ProgressCallback = void (*)(std::size_t current, std::size_t total,
                                  const std::string& device, const std::string& test);
std::optional<BenchReport> runReportIn(const std::string& directory, ProgressCallback progress = nullptr,
                                       BenchCategory category = BenchCategory::Basic);
std::string renderReport(const std::vector<BenchReportRow>& rows,
                         const std::vector<std::string>& hwLines, std::time_t generated);

// A failure belongs to one measurement. Preserve earlier results and keep
// the rest of the queue runnable, including in the headless report.
template <class Operation>
BenchResult checked(Operation operation) {
  try {
    auto result = operation();
    const auto invalid = [](std::optional<double> rate) {
      return rate && (!std::isfinite(*rate) || *rate <= 0);
    };
    if (result.ok && (invalid(result.rate) || invalid(result.txGBps)))
      return {false, "Invalid benchmark rate"};
    return result;
  } catch (const std::bad_alloc&) {
    return {false, "Insufficient memory for benchmark"};
  } catch (const std::exception& error) {
    return {false, error.what()};
  } catch (...) {
    return {false, "Unknown benchmark error"};
  }
}

inline BenchResult availability(const BenchSpec& spec) {
  return checked([&]() -> BenchResult {
    if (!spec.benchmark) return {false, {}};
    if (spec.benchmark->isAvailable()) return {true, {}};
    return {false, spec.benchmark->unavailableReason()};
  });
}

inline BenchResult run(IBenchmark& test) {
  return checked([&] { return test.run(); });
}

inline BenchMeasurement measure(const BenchSpec& spec) {
  auto outcome = availability(spec);
  const bool available = outcome.ok;
  if (available) outcome = run(*spec.benchmark);
  return {spec.metric, spec.backend, spec.version, available, std::move(outcome)};
}

void writeNewReport(const std::filesystem::path& path, const std::string& contents);

// Create a distinct HTML file even if another export uses the same prefix.
std::optional<std::string> saveReport(const std::string& prefix, const std::string& contents);

}  // namespace aiz::bench
