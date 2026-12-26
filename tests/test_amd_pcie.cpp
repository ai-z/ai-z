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
  put<std::uint16_t>(table, 10, 51);
  put<std::uint16_t>(table, 12, 49);
  put<std::uint16_t>(table, 14, 62);
  put<std::uint64_t>(table, 24, 98304);
  put<std::uint16_t>(table, 54, 2380);
  put<std::uint16_t>(table, 56, 417);
  put<std::uint16_t>(table, 60, 25);
  put<std::uint16_t>(table, 62, 26);
  put<std::uint16_t>(table, 104, 801);
  put<std::uint16_t>(table, 108, 1267);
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
  REQUIRE(sensors.powerAverageWatts == 48);
  REQUIRE(!sensors.powerInstantWatts);
  REQUIRE(sensors.energyMilliJoules == 1500);
  REQUIRE(sensors.vrGfxTempC == 51);
  REQUIRE(sensors.vrSocTempC == 49);
  REQUIRE(sensors.vrMemTempC == 62);
  REQUIRE(sensors.socVoltageMv == 801);
  REQUIRE(sensors.memVoltageMv == 1267);
  REQUIRE(sensors.socClockMHz == 417);
  REQUIRE(sensors.videoClockMHz == 25);
  REQUIRE(sensors.dclkMHz == 26);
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
  sensors.powerInstantWatts = 0;
  sensors.pcieReplayCount = 0;
  REQUIRE(!sensors.needsFirmwareRead());

  gpu.write(metrics(120, 3));
  aiz::AmdSmiTelemetry missing;
  sampler.sample(gpu.path, &missing);
  REQUIRE(!missing.throttled);
  REQUIRE(!missing.fanRpm);
  REQUIRE(!missing.videoActivityPct);
  REQUIRE(!missing.voltageMv);
  REQUIRE(!missing.energyMilliJoules);
  REQUIRE(!missing.videoClockMHz);
  REQUIRE(!missing.powerAverageWatts);
}

TEST_CASE("AMD legacy metrics use a narrower energy counter and the first available video clock") {
  FakeGpu gpu;
  auto table = metrics(80, 0);
  put<std::uint16_t>(table, 16, 44);
  put<std::uint16_t>(table, 28, 15);
  put<std::uint16_t>(table, 34, 0);
  put<std::uint32_t>(table, 36, 65536);
  put<std::uint16_t>(table, 64, 401);
  put<std::uint16_t>(table, 66, 0);
  gpu.write(table);
  aiz::AmdPcieSampler sampler;
  aiz::AmdSmiTelemetry t;
  sampler.sample(gpu.path, &t);
  REQUIRE(t.tempC == 44);
  REQUIRE(t.utilPct == 15);
  REQUIRE(t.powerAverageWatts == 0);
  REQUIRE(t.energyMilliJoules == 1000);
  REQUIRE(t.videoClockMHz == 401);
  REQUIRE(t.dclkMHz == 0);
  REQUIRE(!t.jpegUtilPct);
}

TEST_CASE("AMD multi-instance firmware separates power, video, JPEG and cumulative replays") {
  FakeGpu gpu;
  auto table = metrics(360, 5);
  put<std::uint16_t>(table, 10, 51);
  put<std::uint16_t>(table, 12, 0);
  put<std::uint16_t>(table, 14, 31);
  put<std::uint16_t>(table, 16, 0);
  put<std::uint16_t>(table, 20, 64);
  put<std::uint16_t>(table, 24, 101);
  put<std::uint16_t>(table, 26, 0);
  put<std::uint16_t>(table, 86, 38);
  put<std::uint64_t>(table, 88, UINT64_MAX - 1);
  put<std::uint32_t>(table, 104, 0);
  put<std::uint64_t>(table, 144, 13);  // recovery
  put<std::uint64_t>(table, 152, 9007199254740993ULL);
  put<std::uint64_t>(table, 160, 14);  // rollover
  put<std::uint16_t>(table, 314, 1675);
  put<std::uint16_t>(table, 336, 0);
  put<std::uint16_t>(table, 338, 1580);
  put<std::uint16_t>(table, 352, 1250);
  gpu.write(table);
  aiz::AmdPcieSampler sampler;
  aiz::AmdSmiTelemetry t;
  sampler.sample(gpu.path, &t, aiz::AmdPcieSampler::Traffic::Skip);
  REQUIRE(t.watts == 51);
  REQUIRE(t.powerInstantWatts == 51);
  REQUIRE(!t.powerAverageWatts);
  REQUIRE(t.energyMilliJoules == 281474976710655999ULL);
  REQUIRE(t.utilPct == 0);
  REQUIRE(t.memActivityPct == 31);
  REQUIRE(t.videoActivityPct == 64);
  REQUIRE(t.jpegUtilPct == 38);
  REQUIRE(!t.encoderUtilPct);
  REQUIRE(!t.decoderUtilPct);
  REQUIRE(!t.ofaUtilPct);
  REQUIRE(t.gpuClockMHz == 1675);
  REQUIRE(t.videoClockMHz == 0);
  REQUIRE(t.memClockMHz == 1250);
  REQUIRE(t.throttled == false);
  REQUIRE(t.pcieReplayCount == 9007199254740993ULL);

  // Firmware must only fill gaps in higher priority readings.
  t.jpegUtilPct = 0;
  t.pcieReplayCount = 0;
  t.powerInstantWatts = 0;
  sampler.sample(gpu.path, &t);
  REQUIRE(t.jpegUtilPct == 0);
  REQUIRE(t.pcieReplayCount == 0);
  REQUIRE(t.powerInstantWatts == 0);
}

TEST_CASE("AMD partition metrics keep throttle cycles separate from durations and media engines") {
  FakeGpu gpu;
  aiz::AmdPcieSampler sampler;
  struct Layout { unsigned size, rev, counter, partitions, stride, engines; };
  for (const auto& l : {Layout{1664, 6, 32, 306, 168, 32}, Layout{2208, 7, 40, 338, 232, 32},
                        Layout{3872, 8, 40, 338, 440, 40}}) {
    auto table = metrics(l.size, l.rev);
    put<std::uint32_t>(table, l.counter, 7000);
    put<std::uint32_t>(table, l.counter + 8, 0);
    put<std::uint32_t>(table, l.counter + 12, 543);
    put<std::uint16_t>(table, l.partitions, 2);
    const unsigned jpeg = l.partitions + 6 + 32;
    put<std::uint16_t>(table, jpeg, 3);
    put<std::uint16_t>(table, jpeg + l.stride + (l.engines - 1) * 2, 57);
    put<std::uint16_t>(table, jpeg + l.engines * 2, 0);
    put<std::uint16_t>(table, jpeg + 2 * l.stride, 90);  // outside partition count
    gpu.write(table);
    aiz::AmdSmiTelemetry t;
    sampler.sample(gpu.path, &t);
    REQUIRE(t.jpegUtilPct == 57);
    REQUIRE(t.videoActivityPct == 0);
    REQUIRE(t.sampleCycles == 7000);
    REQUIRE(t.pptCycles == 0);
    REQUIRE(t.socketThermalCycles == 543);
    REQUIRE(!t.prochotCycles);
    REQUIRE(!t.powerCapNs);
    REQUIRE(!t.thermalThrottleNs);
    REQUIRE(!t.throttled);
    REQUIRE(!t.pcieReplayCount);
  }
}

TEST_CASE("AMD v1.9 typed attributes reject invalid units, sentinels and partial data") {
  FakeGpu gpu;
  aiz::AmdPcieSampler sampler;
  auto table = metrics(58, 9);
  put<std::uint32_t>(table, 4, 4);
  put<std::uint64_t>(table, 8, (6u << 20) | (25u << 10) | 1);
  put<std::uint64_t>(table, 16, 0);
  put<std::uint64_t>(table, 24, (10u << 24) | (2u << 20) | (41u << 10) | 3);
  put<std::uint16_t>(table, 32, 0);
  put<std::uint16_t>(table, 36, 82);
  put<std::uint64_t>(table, 38, (1u << 24) | (2u << 20) | (35u << 10) | 1);
  put<std::uint16_t>(table, 46, 1100);
  put<std::uint64_t>(table, 48, (2u << 20) | (3u << 10) | 1);  // wrong power unit
  put<std::uint16_t>(table, 56, 150);
  gpu.write(table);
  aiz::AmdSmiTelemetry t;
  sampler.sample(gpu.path, &t);
  REQUIRE(t.pcieReplayCount == 0);
  REQUIRE(t.jpegUtilPct == 82);
  REQUIRE(t.videoClockMHz == 1100);
  REQUIRE(!t.powerInstantWatts);
  put<std::uint32_t>(table, 4, 5);
  gpu.write(table);
  aiz::AmdSmiTelemetry invalid;
  sampler.sample(gpu.path, &invalid);
  REQUIRE(!invalid.pcieReplayCount);
  REQUIRE(!invalid.jpegUtilPct);
}
