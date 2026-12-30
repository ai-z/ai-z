#include "test_framework.h"
#include "fixtures/ort_product.h"

#include <aiz/bench/factory.h>
#include <aiz/dyn/onnxruntime.h>
#include <aiz/metrics/npu_info.h>
#include <aiz/platform/dynlib.h>

#include <array>
#include <barrier>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>

TEST_CASE("Concurrent ORT initialization publishes one result and leaves stderr intact") {
  using aiz::dyn::onnxruntime::api;
  const auto* valid = std::getenv("AI_Z_TEST_ORT");
  REQUIRE(valid != nullptr);
  const auto* path = std::getenv("AI_Z_ONNXRUNTIME_PATH");
  REQUIRE(path != nullptr);
  const bool success = std::string_view(valid) == path;
  // Executing this fallback for an explicit library would leave a marker.
  namespace fs = std::filesystem;
  const auto dir = fs::temp_directory_path() / ("aiz-ort-" + std::to_string(getpid()));
  REQUIRE(fs::create_directory(dir));
  const auto python = dir / "python3";
  std::ofstream(python) << "#!/bin/sh\n: > \"$0.called\"\n";
  fs::permissions(python, fs::perms::owner_all);
  REQUIRE(setenv("PATH", dir.c_str(), 1) == 0);

  std::array<const OrtApi*, 12> pointers{};
  std::array<std::string, 12> errors;
  std::barrier start(static_cast<std::ptrdiff_t>(pointers.size()));
  {
    std::vector<std::jthread> threads;
    for (std::size_t i = 0; i < pointers.size(); ++i) {
      threads.emplace_back([&, i] {
        start.arrive_and_wait();
        if (i % 2) aiz::dyn::onnxruntime::hasCudaProvider();
        pointers[i] = api(&errors[i]);
      });
    }
  }
  const auto usedPython = fs::exists(dir / "python3.called");
  fs::remove_all(dir);
  REQUIRE(!usedPython);
  for (std::size_t i = 0; i < pointers.size(); ++i) {
    REQUIRE(pointers[i] == pointers.front());
    REQUIRE(errors[i] == errors.front());
  }
  if (!success) {
    REQUIRE(!pointers.front());
    REQUIRE(errors[0].find("OrtGetApiBase") != std::string::npos);
    REQUIRE(setenv("AI_Z_ONNXRUNTIME_PATH", valid, 1) == 0);
    REQUIRE(!api());  // Failures are cached too.
    return;
  }
  REQUIRE(pointers.front());
  REQUIRE(errors.front().empty());
  const auto npu = aiz::probeOrtNpuProviders();
  REQUIRE(npu.intelProviderName == "OpenVINOExecutionProvider");
  REQUIRE(npu.amdProviderName == "VitisAIExecutionProvider");
  REQUIRE(!npu.intelNpuAvailable);
  REQUIRE(!npu.amdNpuAvailable);
  auto test = aiz::makeOrtCpuMatMulBenchmark();
  REQUIRE(test->isAvailable());
  const auto outcome = test->run();
  REQUIRE(!outcome.ok);
  REQUIRE(outcome.summary.find("fixture session error") != std::string::npos);

  auto fixture = aiz::platform::loadLibrary({valid});
  REQUIRE(fixture != nullptr);
  bool (*check)() = nullptr;
  REQUIRE(fixture->loadSymbol("aizOrtCheck", check));
  REQUIRE(check());
  void (*product)(FixtureProduct) = nullptr;
  REQUIRE(fixture->loadSymbol("aizOrtProduct", product));
  for (auto mode : {FixtureProduct::Correct, FixtureProduct::Stale, FixtureProduct::WrongShape, FixtureProduct::WrongCorner}) {
    product(mode);
    const auto measured = test->run();
    REQUIRE(measured.ok == (mode == FixtureProduct::Correct));
    REQUIRE(measured.rate.has_value() == measured.ok);
    if (!measured.ok) REQUIRE(measured.summary.find("verification failed") != std::string::npos);
    REQUIRE(check());
  }
}
