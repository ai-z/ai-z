#include "test_framework.h"
#include "../src/aiz/metrics/process_usage.h"
#include "../src/aiz/metrics/telemetry_readings.h"
#include "../src/aiz/bench/gpu_benchmarks.h"
#include "../src/aiz/dyn/rocm_library.h"
#include "../src/aiz/hw/amd_specs.h"
#include "../src/aiz/metrics/amd_process.h"
#include "../src/aiz/metrics/amd_smi.h"
#include "../src/aiz/metrics/gpu_inventory.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace {
namespace fs = std::filesystem;

struct Fixture {
  fs::path root = fs::temp_directory_path() /
      ("ai-z-amd-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

  Fixture() { REQUIRE(fs::create_directory(root)); }
  ~Fixture() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }

  void write(const fs::path& file, const std::string& data) const {
    fs::create_directories((root / file).parent_path());
    std::ofstream output(root / file);
    output << data;
    REQUIRE(output.good());
  }
};

aiz::LinuxGpuDevice radeon(const std::string& slot) {
  aiz::LinuxGpuDevice d;
  d.vendor = aiz::GpuVendor::Amd;
  d.pciSlotName = slot;
  d.driver = "amdgpu";
  return d;
}
}  // namespace

TEST_CASE("AMD hardware matches KFD by full PCI address and fills missing board specs") {
  Fixture gpu;
  auto device = radeon("0001:02:03.1");
  device.sysfsDevicePath = gpu.root.string();
  gpu.write("device", "0x7551\n");
  gpu.write("vbios_version", " 113-EXAMPLE \n");
  gpu.write("mem_info_vram_vendor", "samsung");
  gpu.write("current_link_width", "8");
  gpu.write("current_link_speed", "16.0 GT/s PCIe");
  gpu.write("max_link_width", "16");
  gpu.write("max_link_speed", "32.0 GT/s PCIe");
  gpu.write("hwmon/hwmon1/name", "amdgpu");
  gpu.write("hwmon/hwmon1/power1_cap", "275500000");
  gpu.write("hwmon/hwmon1/power1_cap_min", "210000000");
  gpu.write("hwmon/hwmon1/power1_cap_max", "300000000");
  const auto nodes = gpu.root / "nodes";
  const std::string card = "vendor_id 4098\ndevice_id 30033\nsimd_per_cu 2\n";
  gpu.write("nodes/0/properties", card + "domain 0\nlocation_id 537\nsimd_count 32\n");
  gpu.write("nodes/1/properties", card + "domain 1\nlocation_id 536\nsimd_count 96\n");
  aiz::hw::AmdSpecs s;
  aiz::hw::fillAmdLinuxSpecs(s, device, nodes);
  REQUIRE(!s.computeUnits);
  gpu.write("nodes/2/properties", card + "domain 1\nlocation_id 537\nsimd_count 128\ngfx_target_version 120001\n"
                                         "max_engine_clk_fcompute 2350\n");
  gpu.write("nodes/2/mem_banks/0/properties", "width 256\nmem_clk_max 1258\n");
  gpu.write("nodes/2/caches/0/properties", "level 2\nsize 4096\n");
  gpu.write("nodes/2/caches/1/properties", "level 2\nsize 4096\n");
  gpu.write("nodes/2/caches/2/properties", "level 3\nsize 65536\n");
  aiz::hw::fillAmdLinuxSpecs(s, device, nodes);
  std::vector<std::string> lines;
  aiz::hw::appendAmdSpecs(lines, s);
  for (const auto* expected : {" Architecture: gfx1201", " Compute units: 64", " Memory bus: 256-bit",
                               " Memory vendor: Samsung", " L2 cache: 8 MiB", " L3 cache: 64 MiB",
                               " Max Graphics Clock: 2350 MHz", " Max Memory Clock: 1258 MHz",
                               " Power limit: 275.5 W", " Power range: 210-300 W", " PCIe: 8x@4.0",
                               " PCIe max: 16x@5.0", " Device ID: 0x7551", " VBIOS: 113-EXAMPLE"})
    REQUIRE(std::count(lines.begin(), lines.end(), expected) == 1);

  s.computeUnits = 48;
  s.l2KiB = 512;
  s.l3KiB = 0;
  s.memoryBusBits = 128;
  aiz::hw::fillAmdLinuxSpecs(s, device, nodes);
  REQUIRE(s.computeUnits == 48);
  REQUIRE(s.memoryBusBits == 128);
  REQUIRE(s.l2KiB == 512);
  REQUIRE(s.l3KiB == 65536);
}

TEST_CASE("AMD hardware skips invalid and unavailable readings") {
  Fixture gpu;
  auto device = radeon("0000:00:00.0");
  device.sysfsDevicePath = gpu.root.string();
  gpu.write("device", "0xffff");
  gpu.write("mem_info_vram_vendor", "unknown");
  gpu.write("vbios_version", "N/A");
  gpu.write("hwmon/hwmon0/name", "amdgpu");
  gpu.write("hwmon/hwmon0/power1_cap", "-1");
  gpu.write("hwmon/hwmon0/power1_cap_max", "4294967295");
  gpu.write("max_link_speed", "Unknown");
  gpu.write("nodes/0/properties", "vendor_id 4098\nsimd_count 128\nsimd_per_cu 2\n");
  gpu.write("nodes/1/properties", "vendor_id 4098\ndomain 0\nlocation_id 0\nsimd_count 5\nsimd_per_cu 2\n"
                                  "max_engine_clk_fcompute 4294967295\ngfx_target_version 90010\n");
  aiz::hw::AmdSpecs s;
  aiz::hw::fillAmdLinuxSpecs(s, device, gpu.root / "nodes");
  std::vector<std::string> lines;
  aiz::hw::appendAmdSpecs(lines, s);
  REQUIRE(lines.size() == 1);
  REQUIRE(lines.front() == " Architecture: gfx90a");

  gpu.write("pp_dpm_sclk", "S: 40Mhz *\n1: 500Mhz\n2: 2350Mhz\n");
  gpu.write("pp_dpm_mclk", "0: 96MHz *\n");
  aiz::hw::fillAmdLinuxSpecs(s, device, gpu.root / "nodes");
  REQUIRE(s.graphicsMaxMHz == 2350);
  REQUIRE(!s.memoryMaxMHz);
}

TEST_CASE("AMD sysfs and hwmon preserve units, zero activity and distinct temperature labels") {
  Fixture gpu;
  auto device = radeon("");
  device.sysfsDevicePath = gpu.root.string();
  device.name = "Radeon fixture";
  gpu.write("gpu_busy_percent", "19");
  gpu.write("mem_busy_percent", "0");
  gpu.write("vcn_busy_percent", "0");
  gpu.write("pcie_replay_count", "9007199254740993");
  gpu.write("mem_info_vis_vram_used", "0");
  gpu.write("mem_info_vis_vram_total", "268435456");
  gpu.write("pp_dpm_socclk", "0: 417Mhz *");
  gpu.write("pp_dpm_fclk", "1: 582MHz *");
  gpu.write("mem_info_vram_used", "8589934592");
  gpu.write("mem_info_vram_total", "34359738368");
  gpu.write("mem_info_gtt_used", "536870912");
  gpu.write("mem_info_gtt_total", "1073741824");
  gpu.write("ras/umc_err_count", "ue: 0\nce: 4294967300\nde: 1\n");
  const auto hw = fs::path("hwmon/hwmon2");
  gpu.write(hw / "temp1_label", "junction");
  gpu.write(hw / "temp1_input", "64500");
  gpu.write(hw / "temp2_label", "mem");
  gpu.write(hw / "temp2_input", "52000");
  gpu.write(hw / "temp3_label", "edge");
  gpu.write(hw / "temp3_input", "46000");
  gpu.write(hw / "fan1_input", "0");
  gpu.write(hw / "pwm1", "51");
  gpu.write(hw / "pwm1_max", "255");
  gpu.write(hw / "freq1_input", "2650000000");
  gpu.write(hw / "freq2_input", "1200000000");
  gpu.write(hw / "in0_label", "vddgfx");
  gpu.write(hw / "in0_input", "975");
  gpu.write(hw / "power1_input", "82000000");
  gpu.write(hw / "power1_average", "0");
  gpu.write(hw / "energy1_input", "987654321");
  gpu.write(hw / "power1_cap", "300000000");
  const auto t = aiz::readLinuxGpuTelemetry({device}, 0);
  REQUIRE(t);
  REQUIRE(t->source == "amdgpu-sysfs");
  REQUIRE(t->name == device.name);
  REQUIRE(t->utilPct == 19);
  REQUIRE(t->memActivityPct == 0);
  REQUIRE(t->vramUsedGiB == 8);
  REQUIRE(t->vramTotalGiB == 32);
  REQUIRE(t->gttUsedGiB == 0.5);
  REQUIRE(t->gttTotalGiB == 1);
  REQUIRE(t->eccCorrectable == 4294967300ULL);
  REQUIRE(t->eccUncorrectable == 0);
  REQUIRE(t->eccDeferred == 1);
  REQUIRE(t->tempC == 46);
  REQUIRE(t->hotspotC == 64.5);
  REQUIRE(t->memoryTempC == 52);
  REQUIRE(t->fanRpm == 0);
  REQUIRE(t->fanPct == 20);
  REQUIRE(t->watts == 0);
  REQUIRE(t->powerAverageWatts == 0);
  REQUIRE(t->powerInstantWatts == 82);
  REQUIRE(t->energyMilliJoules == 987654);
  REQUIRE(t->socClockMHz == 417);
  REQUIRE(t->fabricClockMHz == 582);
  REQUIRE(t->pcieReplayCount == 9007199254740993ULL);
  REQUIRE(t->visibleVramUsedGiB == 0);
  REQUIRE(t->visibleVramTotalGiB == 0.25);
  REQUIRE(!t->bar1TotalBytes);
  REQUIRE(t->powerLimitWatts == 300);
  REQUIRE(t->voltageMv == 975);
  REQUIRE(t->gpuClockMHz == 2650);
  REQUIRE(t->memClockMHz == 1200);
  REQUIRE(t->videoActivityPct == 0);
  REQUIRE(!t->encoderUtilPct);
  REQUIRE(!t->decoderUtilPct);
  REQUIRE(!t->throttled);
  REQUIRE(!t->pcieTotalGBps());

  fs::remove(gpu.root / hw / "temp3_input");
  gpu.write(hw / "in0_label", "unrelated");
  gpu.write(hw / "pwm1_max", "0");
  gpu.write(hw / "freq1_input", "-1");
  gpu.write("gpu_busy_percent", "101");
  gpu.write("mem_busy_percent", "bad");
  gpu.write("vcn_busy_percent", "101");
  gpu.write("mem_info_vis_vram_used", "-1");
  gpu.write("pcie_replay_count", "18446744073709551615");
  gpu.write(hw / "energy1_input", "-1");
  gpu.write(hw / "power1_average", "18446744073709551615");
  const auto bad = aiz::readLinuxGpuTelemetry({device}, 0);
  REQUIRE(bad);
  REQUIRE(!bad->utilPct);
  REQUIRE(!bad->memActivityPct);
  REQUIRE(!bad->voltageMv);
  REQUIRE(!bad->visibleVramUsedGiB);
  REQUIRE(!bad->videoActivityPct);
  REQUIRE(!bad->pcieReplayCount);
  REQUIRE(!bad->energyMilliJoules);
  REQUIRE(!bad->powerAverageWatts);
  REQUIRE(bad->watts == 82);
  REQUIRE(!bad->fanPct);
  REQUIRE(!bad->tempC);
  REQUIRE(!bad->gpuClockMHz);

  gpu.write("pp_dpm_sclk", "S: 13Mhz *\n1: 500Mhz\n2: 2350Mhz\n");
  gpu.write("pp_dpm_mclk", "0: 96MHz\n1: 900MHz *\n");
  REQUIRE(aiz::readLinuxGpuTelemetry({device}, 0).value().gpuClockMHz == 13);
  REQUIRE(aiz::readLinuxGpuTelemetry({device}, 0).value().memClockMHz == 1200);
  fs::remove(gpu.root / hw / "freq2_input");
  REQUIRE(aiz::readLinuxGpuTelemetry({device}, 0).value().memClockMHz == 900);
  gpu.write("pp_dpm_sclk", "0: 800Mhz\n1: 2350Mhz\n");
  REQUIRE(!aiz::readLinuxGpuTelemetry({device}, 0).value().gpuClockMHz);
}

TEST_CASE("Per-field AMD fallback retains real zero readings") {
  aiz::LinuxGpuTelemetry smi, legacy;
  smi.source = "amd-smi";
  smi.utilPct = 0;
  smi.watts = 0;
  smi.vramUsedGiB = 0;
  legacy.source = "rocm-smi";
  legacy.utilPct = 75;
  legacy.watts = 89;
  legacy.vramUsedGiB = 10;
  legacy.vramTotalGiB = 32;
  legacy.tempC = 46;
  aiz::fillMissingAmdSensors(smi, legacy);
  REQUIRE(smi.source == "amd-smi");
  REQUIRE(smi.utilPct == 0);
  REQUIRE(smi.watts == 0);
  REQUIRE(smi.vramUsedGiB == 0);
  REQUIRE(smi.tempC == 46);
  REQUIRE(smi.vramTotalGiB == 32);
}

TEST_CASE("Mixed GPU inventory and AMD process samples use PCI addresses and distinct DRM clients") {
  using namespace std::chrono_literals;
  Fixture proc;
  aiz::LinuxGpuDevice nvidia;
  nvidia.vendor = aiz::GpuVendor::Nvidia;
  const aiz::GpuInventory inventory(1, {radeon("0000:07:00.0"), nvidia, radeon("0000:01:00.0")});
  REQUIRE(inventory.size() == 3);
  REQUIRE(!inventory.device(0));
  REQUIRE(inventory.device(1)->pciSlotName == "0000:07:00.0");
  REQUIRE(inventory.device(2)->pciSlotName == "0000:01:00.0");
  REQUIRE(!inventory.device(3));
  aiz::AmdProcessSampler sampler(inventory.drm, inventory.nvmlCount);
  fs::create_directories(proc.root / "123/fd");
  for (auto fd : {"3", "4", "5", "6", "7"})
    fs::create_symlink("/dev/dri/renderD128", proc.root / "123/fd" / fd);
  const std::string client = "drm-driver: amdgpu\ndrm-client-id: 23\ndrm-pdev: ";
  const auto update = [&](std::uint64_t ns) {
    const auto info = client + "0000:01:00.0\ndrm-memory-vram: 2048 MiB\ndrm-resident-vram: 1048576 KiB\n"
                               "drm-resident-gtt: 0 KiB\ndrm-engine-capacity-compute: 2\ndrm-engine-compute: " +
                      std::to_string(ns) + " ns\n";
    proc.write("123/fdinfo/3", info);
    proc.write("123/fdinfo/4", info);
  };
  update(0);
  proc.write("123/fdinfo/5", client + "0000:07:00.0\ndrm-memory-vram: 512 MiB\ndrm-engine-gfx: 1 ns\n");
  proc.write("123/fdinfo/6", client + "0000:08:00.0\ndrm-memory-vram: 8 MiB\n");
  proc.write("123/fdinfo/7", "drm-driver: amdgpu\ndrm-client-id: 24\ndrm-pdev: 0000:01:00.0\n"
                             "drm-memory-vram: 256 MiB\ndrm-memory-gtt: -1 MiB\n");
  const std::vector<aiz::CpuProcessInfo> processes{{.pid = 123}, {.pid = 456}};
  const auto now = aiz::AmdProcessSampler::Clock::now();
  auto rows = sampler.sample(processes, now, proc.root);
  REQUIRE(rows.size() == 2);
  REQUIRE(rows[0].gpuIndex == 1);
  REQUIRE(rows[0].vramGiB == 0.5);
  REQUIRE(!rows[0].gttGiB);
  REQUIRE(rows[1].gpuIndex == 2);
  REQUIRE(rows[1].vramGiB == 1.25);
  REQUIRE(rows[1].gttGiB == 0);
  REQUIRE(!rows[1].gpuUtilPct);
  update(500000000);
  rows = sampler.sample(processes, now + 1s, proc.root);
  REQUIRE(rows.size() == 2);
  REQUIRE(rows[0].gpuUtilPct == 0);
  REQUIRE(rows[1].gpuUtilPct == 25);
  update(0);
  REQUIRE(!sampler.sample(processes, now + 2s, proc.root).at(1).gpuUtilPct);
  REQUIRE(sampler.sample({}, now + 3s, proc.root).empty());
  REQUIRE(!sampler.sample(processes, now + 4s, proc.root).at(1).gpuUtilPct);
  auto reused = processes;
  reused.front().startTicks = 99;
  update(600000000);
  REQUIRE(!sampler.sample(reused, now + 5s, proc.root).at(1).gpuUtilPct);
}

TEST_CASE("ROCm version comes from the selected distribution and excludes package suffixes") {
  Fixture rocm;
  const auto lib = rocm.root / "lib";
  REQUIRE(aiz::dyn::rocmVersionAt(lib).empty());
  rocm.write(".info/version", "ROCm-SMI 7.1\n");
  REQUIRE(aiz::dyn::rocmVersionAt(lib).empty());
  rocm.write("core/.info/version", "10.2.0\n");
  REQUIRE(aiz::dyn::rocmVersionAt(lib) == "10.2.0");
  rocm.write(".info/version", " 6.3.2-12345\n");
  REQUIRE(aiz::dyn::rocmVersionAt(lib) == "6.3.2");
}

TEST_CASE("AMD benchmarks include the runtime-loaded ROCm HIP suite and portable backends") {
  const auto gpu = radeon("0000:07:00.0");
  const auto tests = aiz::makeGpuBenchmarks(1, {1, {gpu}}, 2);
  unsigned hip = 0, portable = 0;
  for (const auto& test : tests) {
    const auto name = test.benchmark->name();
    REQUIRE(name.starts_with(test.backend));
    if (name.starts_with("ROCm HIP ")) ++hip;
    if (name.find("OpenCL") != std::string::npos || name.find("Vulkan") != std::string::npos) ++portable;
    REQUIRE(name.find("CUDA") == std::string::npos);
  }
  REQUIRE(portable == 18);
#if defined(AI_Z_ENABLE_HIP)
  REQUIRE(hip == 12);
  for (const auto& test : aiz::makeGpuBenchmarks(0, {0, {radeon("bad-slot")}}, 1)) {
    if (test.backend != "ROCm") continue;
    REQUIRE(test.version.empty());
    REQUIRE(!test.benchmark->isAvailable());
    REQUIRE(!test.benchmark->unavailableReason().empty());
    REQUIRE(!test.benchmark->run().ok);
  }
#else
  REQUIRE(hip == 0);
#endif
  REQUIRE(tests.size() == portable + hip);

  // Opt in on a real machine. The ordinary suite does not need a GPU.
  const char* run = std::getenv("AI_Z_TEST_HIP");
  if (!run || std::string(run) != "1") return;
  const auto inventory = aiz::detectGpus();
  unsigned checked = 0;
  for (unsigned i = 0; i < inventory.size(); ++i) {
    const auto* device = inventory.device(i);
    if (!device || device->vendor != aiz::GpuVendor::Amd) continue;
    auto suite = aiz::makeGpuBenchmarks(i, inventory, inventory.size());
    unsigned passed = 0;
    for (const auto& test : suite) {
      if (test.backend != "ROCm" || !test.benchmark->isAvailable()) continue;
      const auto result = test.benchmark->run();
      REQUIRE(result.ok);
      REQUIRE(result.rate.value() > 0);
      REQUIRE(std::isfinite(result.rate.value()));
      if (test.metric == aiz::BenchMetric::Pcie) {
        REQUIRE(result.txGBps.value() > 0);
        REQUIRE(std::isfinite(result.txGBps.value()));
      } else if (test.metric != aiz::BenchMetric::GemmFp16 && test.metric != aiz::BenchMetric::GemmBf16 &&
                 test.metric != aiz::BenchMetric::GemmInt8) {
        ++passed;
      }
    }
    if (passed) {
      REQUIRE(passed == 8);
      ++checked;
    }
  }
  REQUIRE(checked > 0);
}

TEST_CASE("User process enrichment keeps only selected PIDs, per-adapter zeros and missing memory") {
  const std::vector<aiz::AmdProcessInfo> amd{{123, 2, 18, 2, 0}, {999, 2, 10, 4, 0}};
  const std::vector<aiz::NvmlProcessInfo> nvml{
      {123, 0, 0, 40, true}, {123, 1, 0, 0, false}, {999, 0, 4, 10, true}};
  const auto rows = aiz::metrics::joinProcesses(
      {{123, "task", "", 2, 100, 50}, {321, "shell", "", 0, 100, 60}}, amd, nvml);
  REQUIRE(rows.size() == 2);
  REQUIRE(rows[0].cpu.startTicks == 50);
  REQUIRE(rows[0].gpus.size() == 3);
  REQUIRE(rows[0].gpus[0].index == 2);
  REQUIRE(rows[0].gpus[0].gttUsedGiB == 0);
  REQUIRE(rows[0].gpus[1].vramUsedGiB == 0);
  REQUIRE(!rows[0].gpus[2].vramUsedGiB);
  REQUIRE(rows[1].gpus.empty());
}

TEST_CASE("Hotplugged and unreadable hwmon entries do not suppress working sensors") {
  Fixture hw;
  hw.write("cpu/name", "k10temp");
  hw.write("cpu/temp1_label", "Tctl");
  hw.write("cpu/temp1_input", "61000");
  fs::create_symlink("gone", hw.root / "gone");
  fs::create_symlink("temp2_input", hw.root / "cpu/temp2_input");
  const auto values = aiz::metrics::readCpuTemperatures(hw.root);
  REQUIRE(values.size() == 1);
  REQUIRE(values.front() == 61);
  fs::remove_all(hw.root / "cpu");
  REQUIRE(aiz::metrics::readCpuTemperatures(hw.root).empty());
}
