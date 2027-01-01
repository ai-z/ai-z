// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace aiz {

struct BenchmarkFilter {
  // Empty device/backend selects all. GPU indices refer to the unified inventory.
  std::string device;
  std::optional<unsigned> gpu;
  std::string backend;
  std::optional<std::vector<std::string>> metrics;
  // Select one CLI category. Metrics further narrow the selected category.
  std::string category = "basic";
};

struct BenchmarkInfo {
  std::string device, name, backend, version, metric, unit;
  bool available = false;
  std::optional<std::string> error;
  std::string category;
};

struct BenchmarkResult : BenchmarkInfo {
  bool success = false;
  std::optional<double> value, txGBps;
  bool emulated = false;
  std::string workload, summary;
};

// Called before checking each entry, including unavailable tests. Throw to cancel.
using BenchmarkProgress = std::function<void(std::size_t current, std::size_t total,
    const std::string& device, const std::string& metric, const std::string& backend)>;

std::vector<BenchmarkInfo> listBenchmarks(const BenchmarkFilter& filter = {},
                                          const BenchmarkProgress& progress = {});
std::vector<BenchmarkResult> benchmark(const BenchmarkFilter& filter = {},
                                       const BenchmarkProgress& progress = {},
                                       const std::optional<std::filesystem::path>& reportPath = {});

}  // namespace aiz
