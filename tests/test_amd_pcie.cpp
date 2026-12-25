#include "../src/aiz/metrics/amd_pcie.h"
#include "test_framework.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

namespace {

struct FakeGpu {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("ai-z-pcie-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  FakeGpu() { REQUIRE(std::filesystem::create_directory(path)); }
  ~FakeGpu() { std::filesystem::remove_all(path); }

  void write(const std::vector<char>& data) const {
    std::ofstream(path / "gpu_metrics", std::ios::binary).write(data.data(), data.size());
  }
};

template <typename T>
void put(std::vector<char>& table, std::size_t offset, T value) {
  std::memcpy(table.data() + offset, &value, sizeof(value));
}

std::vector<char> metrics(std::uint16_t size, char revision) {
  std::vector<char> table(size, static_cast<char>(0xff));
  put(table, 0, size);
  table[2] = 1;
  table[3] = revision;
  return table;
}

}  // namespace

TEST_CASE("AMD PCIe link prefers the GPU over the VM and never substitutes capacity for traffic") {
  FakeGpu gpu;
  std::ofstream(gpu.path / "current_link_speed") << "32.0 GT/s PCIe\n";
  std::ofstream(gpu.path / "current_link_width") << "8\n";
  auto table = metrics(120, 3);
  put<std::uint16_t>(table, 74, 16);
  put<std::uint16_t>(table, 76, 160);
  gpu.write(table);
  aiz::AmdPcieSampler sampler;
  auto sample = sampler.sample(gpu.path);
  REQUIRE(sample.link);
  REQUIRE(sample.link->generation == 4);
  REQUIRE(sample.link->width == 16);
  REQUIRE(!sample.combinedGBps);
  REQUIRE(!sample.estimated);
  REQUIRE(!sample.sampling);

  table.resize(76);
  gpu.write(table);
  sample = sampler.sample(gpu.path);
  REQUIRE(sample.link);
  REQUIRE(sample.link->generation == 5);
  REQUIRE(sample.link->width == 8);
  std::ofstream(gpu.path / "current_link_speed") << "Unknown speed\n";
  REQUIRE(!sampler.sample(gpu.path).link);
}

TEST_CASE("AMD firmware reports one combined rate, including zero, only for known valid tables") {
  FakeGpu gpu;
  aiz::AmdPcieSampler sampler;
  auto table = metrics(360, 5);
  put<std::uint64_t>(table, 128, 888);  // accumulated field
  gpu.write(table);
  REQUIRE(!sampler.sample(gpu.path).combinedGBps);
  put<std::uint64_t>(table, 136, 0);
  gpu.write(table);
  auto idle = sampler.sample(gpu.path);
  REQUIRE(idle.combinedGBps == 0.0);
  REQUIRE(!idle.estimated);
  REQUIRE(!idle.link);
  table[3] = 10;
  gpu.write(table);
  REQUIRE(!sampler.sample(gpu.path).combinedGBps);

  table = metrics(2208, 7);
  put<std::uint16_t>(table, 68, 16);
  put<std::uint16_t>(table, 70, 320);
  put<std::uint64_t>(table, 96, 27);
  gpu.write(table);
  auto busy = sampler.sample(gpu.path);
  REQUIRE(busy.link);
  REQUIRE(busy.link->generation == 5);
  REQUIRE(busy.combinedGBps == 27.0);
  REQUIRE(!busy.estimated);
}

TEST_CASE("AMD metrics v1.9 reads scalar attributes with matching units and rejects truncation") {
  FakeGpu gpu;
  aiz::AmdPcieSampler sampler;
  auto table = metrics(44, 9);
  put<std::uint32_t>(table, 4, 3);
  put<std::uint64_t>(table, 8, (2u << 20) | (16u << 10) | 1);
  put<std::uint16_t>(table, 16, 8);
  put<std::uint64_t>(table, 18, (7u << 24) | (2u << 20) | (17u << 10) | 1);
  put<std::uint16_t>(table, 26, 160);
  put<std::uint64_t>(table, 28, (8u << 24) | (6u << 20) | (23u << 10) | 1);
  put<std::uint64_t>(table, 36, 12);
  gpu.write(table);
  const auto sample = sampler.sample(gpu.path);
  REQUIRE(sample.link);
  REQUIRE(sample.link->width == 8);
  REQUIRE(sample.link->generation == 4);
  REQUIRE(sample.combinedGBps == 12.0);
  put<std::uint64_t>(table, 28, (6u << 20) | (23u << 10) | 1);
  gpu.write(table);
  REQUIRE(!sampler.sample(gpu.path).combinedGBps);
  put<std::uint64_t>(table, 28, (8u << 24) | (6u << 20) | (23u << 10) | 2);
  gpu.write(table);
  REQUIRE(!sampler.sample(gpu.path).combinedGBps);
}

TEST_CASE("AMD packet estimates use RX then TX, preserve idle samples and reject malformed data") {
  const auto rates = aiz::parseAmdPcieBw("8192 4096 256\n");
  REQUIRE(rates);
  REQUIRE(rates->rxMBps == 2.0);
  REQUIRE(rates->txMBps == 1.0);
  REQUIRE(!aiz::parseAmdPcieBw("-1 10 256"));
  REQUIRE(!aiz::parseAmdPcieBw("1 2"));
  REQUIRE(!aiz::parseAmdPcieBw("0 0 0"));
  REQUIRE(!aiz::parseAmdPcieBw("1 2 256 extra"));

  FakeGpu gpu;
  std::ofstream(gpu.path / "pcie_bw") << "0 8192 128\n";
  aiz::AmdPcieSampler sampler;
  REQUIRE(!sampler.sample(gpu.path, nullptr, aiz::AmdPcieSampler::Traffic::Skip).sampling);
  auto sample = sampler.sample(gpu.path);
  REQUIRE(sample.sampling);
  for (int attempt = 0; attempt < 100 && !sample.estimated; ++attempt) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    sample = sampler.sample(gpu.path);
  }
  REQUIRE(sample.estimated);
  REQUIRE(sample.estimated->rxMBps == 0.0);
  REQUIRE(sample.estimated->txMBps == 1.0);
  REQUIRE(!sample.combinedGBps);
}

TEST_CASE("AMD firmware fills missing sensors even when SMI already supplied the PCIe link") {
  FakeGpu gpu;
  auto table = metrics(120, 3);
  put<std::uint16_t>(table, 4, 45);
  put<std::uint16_t>(table, 6, 63);
  put<std::uint16_t>(table, 16, 17);
  put<std::uint16_t>(table, 22, 48);
  put<std::uint16_t>(table, 8, 58);
  put<std::uint16_t>(table, 18, 83);
  put<std::uint16_t>(table, 20, 0);
  put<std::uint16_t>(table, 54, 2380);
  put<std::uint16_t>(table, 58, 1260);
  put<std::uint32_t>(table, 68, 0);
  put<std::uint16_t>(table, 72, 1300);
  put<std::uint16_t>(table, 74, 8);
  put<std::uint16_t>(table, 76, 80);
  put<std::uint16_t>(table, 106, 952);
  gpu.write(table);
  aiz::AmdSmiTelemetry sensors;
  sensors.metricsRevision = 3;
  sensors.pcieLinkGen = 4;
  sensors.pcieLinkWidth = 16;
  sensors.memActivityPct = 0;
  aiz::AmdPcieSampler sampler;
  const auto sample = sampler.sample(gpu.path, &sensors);
  REQUIRE(sample.link);
  REQUIRE(sample.link->generation == 4);
  REQUIRE(sample.link->width == 16);
  REQUIRE(sensors.tempC == 45);
  REQUIRE(sensors.utilPct == 17);
  REQUIRE(sensors.watts == 48);
  REQUIRE(sensors.hotspotC == 63);
  REQUIRE(sensors.memoryTempC == 58);
  REQUIRE(sensors.memActivityPct == 0);
  REQUIRE(sensors.videoActivityPct == 0);
  REQUIRE(!sensors.encoderUtilPct);
  REQUIRE(!sensors.decoderUtilPct);
  REQUIRE(sensors.gpuClockMHz == 2380);
  REQUIRE(sensors.memClockMHz == 1260);
  REQUIRE(sensors.fanRpm == 1300);
  REQUIRE(sensors.throttled == false);
  REQUIRE(sensors.voltageMv == 952);
  REQUIRE(!sensors.needsFirmwareRead());
  sensors.metricsRevision = 4;
  REQUIRE(sensors.needsFirmwareRead());
  sensors.pcieCombinedGBps = 0;
  REQUIRE(!sensors.needsFirmwareRead());

  gpu.write(metrics(120, 3));
  aiz::AmdSmiTelemetry missing;
  sampler.sample(gpu.path, &missing);
  REQUIRE(!missing.throttled);
  REQUIRE(!missing.fanRpm);
  REQUIRE(!missing.videoActivityPct);
  REQUIRE(!missing.voltageMv);
}
