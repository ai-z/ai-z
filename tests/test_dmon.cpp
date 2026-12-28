#include "test_framework.h"
#include "../src/aiz/dmon.h"
#include "../src/aiz/snapshot/gpu_snapshot.h"
#if defined(AI_Z_PLATFORM_LINUX)
#include "../src/aiz/metrics/gpu_reader.h"
#include <filesystem>
#include <fstream>
#endif

#include <initializer_list>
#include <sstream>

namespace {

using aiz::dmon::Options;
using aiz::dmon::monitor;
using aiz::metrics::GpuTelemetry;

std::string parseArgs(Options& opts, std::initializer_list<std::string_view> args) {
  return aiz::dmon::parse({args.begin(), args.size()}, opts);
}

auto fixedPoll(aiz::dmon::ReadGpu read) {
  return [read] { return read; };
}

aiz::GpuInventory mixedGpus() {
  aiz::LinuxGpuDevice amd, intel;
  amd.vendor = aiz::GpuVendor::Amd;
  intel.vendor = aiz::GpuVendor::Intel;
  return {1, {amd, intel}};
}

}  // namespace

TEST_CASE("dmon defaults to continuous sampling and accepts ordered GPU and metric selections") {
  Options opts;
  REQUIRE(parseArgs(opts, {}).empty());
  REQUIRE(opts.ids.empty());
  REQUIRE(opts.groups == "puc");
  REQUIRE(opts.delay.count() == 1000);
  REQUIRE(opts.count == 0);
  REQUIRE(parseArgs(opts, {"-i", "2,0,2", "--delay=0.25", "-c", "3", "--select", "mtpmt",
                           "-o", "DT", "--format", "csv,noheader,nounit"}).empty());
  REQUIRE((opts.ids == std::vector<unsigned>{2, 0}));
  REQUIRE(opts.groups == "mtp");
  REQUIRE(opts.delay.count() == 250);
  REQUIRE(opts.count == 3);
  REQUIRE(opts.date);
  REQUIRE(opts.time);
  REQUIRE(opts.csv);
  REQUIRE(!opts.header);
  REQUIRE(!opts.units);
}

TEST_CASE("dmon rejects malformed input instead of starting an endless stream") {
  for (const auto* arg : {"--id=", "--id=-1", "--id=2,", "--id=1,,2", "--count=0", "--count=2x",
                          "--count=-1", "--count=4294967296", "--delay=nan", "--delay=0", "--delay=1e12",
                          "--select=z", "--select=", "--options=Z", "--format=json", "--format=csv,",
                          "-i", "-d", "-s", "-c", "--snapshot"}) {
    Options opts;
    REQUIRE(!parseArgs(opts, {arg}).empty());
  }
}

TEST_CASE("dmon prints the header first and samples only requested devices once per round") {
  Options opts;
  REQUIRE(parseArgs(opts, {"--id=2,0", "-s", "um", "--count=2", "-d", "0.01", "--csv"}).empty());
  std::ostringstream out, error;
  const std::string header = "gpu,util[%],mem[%],enc[%],dec[%],vid[%],sm[%],clients[%],used[MiB],total[MiB],vram[%]\n";
  std::vector<unsigned> calls;
  auto read = [&](unsigned id) -> std::optional<GpuTelemetry> {
    if (calls.empty()) REQUIRE(out.str() == header);
    calls.push_back(id);
    if (id == 2) return std::nullopt;
    GpuTelemetry gpu;
    gpu.utilPct = 0;
    gpu.clientBusyPct = 38.5;
    gpu.memUtilPct = 88;
    gpu.memActivityPct = 12;
    gpu.vramUsedGiB = 1.5;
    gpu.vramTotalGiB = 8;
    return gpu;
  };
  std::vector<std::size_t> starts;
  auto beginPoll = [&] {
    starts.push_back(calls.size());
    return read;
  };
  REQUIRE(monitor(opts, mixedGpus(), beginPoll, out, error) == 0);
  REQUIRE((starts == std::vector<std::size_t>{0, 2}));
  REQUIRE(error.str().empty());
  REQUIRE((calls == std::vector<unsigned>{2, 0, 2, 0}));
  const std::string sample = "2,-,-,-,-,-,-,-,-,-,-\n0,0,12,-,-,-,-,38.5,1536,8192,18.8\n";
  REQUIRE(out.str() == header + sample + sample);
}

TEST_CASE("dmon distinguishes measured, combined and estimated PCIe readings and keeps integer counters") {
  Options opts;
  REQUIRE(parseArgs(opts, {"-c", "1", "-s", "tev", "--format=csv,nounit"}).empty());
  std::ostringstream out, error;
  auto read = [](unsigned id) {
    GpuTelemetry gpu;
    if (id == 1) {
      gpu.pcieCombinedGBps = 2.5;
      gpu.eccCorrectable = 9007199254740993ULL;
      gpu.eccUncorrectable = 0;
      gpu.throttled = false;
    } else {
      gpu.pcieRxMBps = 1024;
      gpu.pcieTxMBps = 0;
      gpu.pcieEstimated = id == 2;
    }
    return gpu;
  };
  REQUIRE(monitor(opts, mixedGpus(), fixedPoll(read), out, error) == 0);
  REQUIRE(out.str() == "gpu,rxpci,txpci,pcie,est,ecc_cor,ecc_unc,ecc_def,throt\n"
                       "0,1024.0,0.0,1.074,0,-,-,-,-\n"
                       "1,-,-,2.500,0,9007199254740993,0,-,0\n"
                       "2,1024.0,0.0,1.074,1,-,-,-,-\n");
}

TEST_CASE("dmon validates the whole device list before writing or polling") {
  Options opts;
  opts.count = 1;
  opts.ids = {0, 3};
  std::ostringstream out, error;
  int calls = 0;
  auto beginPoll = [&] {
    ++calls;
    return [](unsigned) { return GpuTelemetry{}; };
  };
  REQUIRE(monitor(opts, {0, {}}, beginPoll, out, error) != 0);
  REQUIRE(error.str().find("No GPUs") != std::string::npos);
  REQUIRE(monitor(opts, mixedGpus(), beginPoll, out, error) != 0);
  REQUIRE(error.str().find("GPU index 3") != std::string::npos);
  REQUIRE(out.str().empty());
  REQUIRE(calls == 0);
}

TEST_CASE("dmon lists all GPUs once before sampling and keeps only the index in each row") {
  Options opts;
  REQUIRE(parseArgs(opts, {"-c", "2", "-d", "0.01", "-s", "cf", "-i", "1"}).empty());
  aiz::LinuxGpuDevice first, second, third;
  first.name = "NVIDIA GeForce RTX 4060 Ti";
  first.dedicatedBytes = 16380ULL << 20;
  second.name = "AMD Radeon";
  second.dedicatedBytes = 8ULL << 30;
  third.name = "Integrated GPU";
  const aiz::GpuInventory inventory{0, {first, second, third}};
  const std::string header = "# GPU 0 = NVIDIA GeForce RTX 4060 Ti (16 GiB)\n"
                             "# GPU 1 = AMD Radeon (8 GiB)\n"
                             "# GPU 2 = Integrated GPU\n\n"
                             "# gpu  mclk  pclk  fan    rpm\n"
                             "# Idx   MHz   MHz    %    RPM\n";
  const std::string sample = "    1  8751     -    0      -\n";
  std::ostringstream out, error;
  unsigned calls = 0;
  auto read = [&](unsigned id) {
    if (calls == 0) REQUIRE(out.str() == header);
    REQUIRE(id == 1);
    ++calls;
    GpuTelemetry gpu;
    gpu.memClockMHz = 8751;
    gpu.fanPct = 0;
    return gpu;
  };
  REQUIRE(monitor(opts, inventory, fixedPoll(read), out, error) == 0);
  REQUIRE(calls == 2);
  REQUIRE(out.str() == header + sample + sample);
  out.str("");
  REQUIRE(parseArgs(opts, {"--format=noheader", "-c", "1"}).empty());
  REQUIRE(monitor(opts, inventory, fixedPoll(read), out, error) == 0);
  REQUIRE(out.str() == sample);
}

#if defined(AI_Z_PLATFORM_LINUX)
TEST_CASE("dmon maps AMD and Intel sysfs devices after NVML and rereads live counters") {
  namespace fs = std::filesystem;
  struct Fixture {
    fs::path root = fs::temp_directory_path() /
        ("ai-z-dmon-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Fixture() {
      std::error_code ec;
      fs::remove_all(root, ec);
    }
  } fixture;
  auto inventory = mixedGpus();
  const auto amd = fixture.root / "amd";
  const auto intel = fixture.root / "intel";
  REQUIRE(fs::create_directories(amd));
  REQUIRE(fs::create_directories(intel));
  inventory.drm[0].sysfsDevicePath = amd.string();
  inventory.drm[1].sysfsDevicePath = intel.string();
  std::ofstream(amd / "gpu_busy_percent") << "0";
  std::ofstream(amd / "mem_busy_percent") << "13";
  std::ofstream(intel / "gt_busy_percent") << "41";
  aiz::metrics::GpuReader reader(inventory, {.pcieTraffic = false});
  Options opts;
  REQUIRE(parseArgs(opts, {"-c", "2", "-d", "0.01", "-s", "u", "-i", "2,1", "--format=csv,noheader"}).empty());
  std::ostringstream out, error;
  auto read = [&](unsigned id) {
    auto gpu = reader.read(id);
    if (id == 1) std::ofstream(amd / "gpu_busy_percent") << "55";
    return gpu;
  };
  REQUIRE(monitor(opts, inventory, fixedPoll(read), out, error) == 0);
  REQUIRE(out.str() == "2,41,-,-,-,-,-,-\n1,0,13,-,-,-,-,-\n"
                       "2,41,-,-,-,-,-,-\n1,55,13,-,-,-,-,-\n");
}
#endif

TEST_CASE("dmon exposes extra board counters only in selected groups and preserves units") {
  Options opts;
  REQUIRE(parseArgs(opts, {"-s", "bral", "--csv", "-c", "1", "-i", "0,1"}).empty());
  std::ostringstream out, error;
  auto read = [](unsigned id) {
    GpuTelemetry gpu;
    if (id) return gpu;
    gpu.source = "nvml";
    gpu.pstate = "P2";
    gpu.powerLimitWatts = 165;
    gpu.powerAverageWatts = 34.123;
    gpu.powerInstantWatts = 40.25;
    gpu.energyMilliJoules = 9007199254740993ULL;
    gpu.powerCapNs = 123456789000;
    gpu.thermalThrottleNs = 0;
    gpu.swThermalSlowdownNs = 0;
    gpu.hwPowerBrakeNs = 0;
    gpu.jpegUtilPct = 0;
    gpu.ofaUtilPct = 10;
    gpu.videoClockMHz = 2100;
    gpu.pcieLinkGen = 4;
    gpu.pcieLinkWidth = 8;
    gpu.pcieReplayCount = 42;
    gpu.bar1UsedBytes = 1572864;
    gpu.bar1TotalBytes = 1ULL << 34;
    return gpu;
  };
  REQUIRE(monitor(opts, mixedGpus(), fixedPoll(read), out, error) == 0);
  REQUIRE(out.str() == "gpu,pstate,limit[W],avgpwr[W],instpwr[W],energy[mJ],pwrcap[ns],thermal[ns],"
                       "swtherm[ns],hwtherm[ns],hwbrake[ns],jpeg[%],ofa[%],vclk[MHz],gen,lanes,"
                       "replays[count],bar1[MiB],bar1total[MiB]\n"
                       "0,P2,165.000,34.123,40.250,9007199254740993,123456789000,0,0,-,0,0,10,2100,4,8,42,1.50,16384.00\n"
                       "1,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-\n");
}

TEST_CASE("dmon reports AMD power policy, firmware cycles and board measurements per GPU") {
  Options opts;
  REQUIRE(parseArgs(opts, {"-s", "all"}).empty());
  REQUIRE(opts.groups.ends_with("hxiq"));
  REQUIRE(parseArgs(opts, {"-s", "bahx", "--csv", "-c", "1", "-i", "1,2"}).empty());
  std::ostringstream out, error;
  auto read = [](unsigned id) {
    GpuTelemetry gpu;
    if (id == 2) return gpu;
    gpu.source = "amdgpu-sysfs";
    gpu.pstate = "auto";
    gpu.powerAverageWatts = 0;
    gpu.powerInstantWatts = 11.5;
    gpu.jpegUtilPct = 34;
    gpu.videoClockMHz = 0;
    gpu.sampleCycles = 7000;
    gpu.pptCycles = 0;
    gpu.socketThermalCycles = 32;
    gpu.voltageMv = 650;
    gpu.socVoltageMv = 815;
    gpu.memVoltageMv = 1267;
    gpu.vrGfxTempC = 27;
    gpu.vrSocTempC = 23;
    gpu.vrMemTempC = 28;
    gpu.socClockMHz = 417;
    gpu.fabricClockMHz = 582;
    gpu.dclkMHz = 25;
    gpu.visibleVramUsedGiB = 0;
    gpu.visibleVramTotalGiB = 0.25;
    gpu.gttUsedGiB = 1;
    gpu.gttTotalGiB = 4;
    return gpu;
  };
  REQUIRE(monitor(opts, mixedGpus(), fixedPoll(read), out, error) == 0);
  REQUIRE(out.str() == "gpu,pstate,limit[W],avgpwr[W],instpwr[W],energy[mJ],jpeg[%],ofa[%],vclk[MHz],"
                       "samples[cycles],prochot[cycles],ppt[cycles],socketthm[cycles],vrthm[cycles],hbmthm[cycles],"
                       "volt[mV],socvolt[mV],memvolt[mV],vrgfx[C],vrsoc[C],vrmem[C],socclk[MHz],fclk[MHz],dclk[MHz],"
                       "visused[MiB],vistotal[MiB],gtt[MiB],gtttotal[MiB],cap[GB/s],link[%],pcie_mode\n"
                       "1,auto,-,0.000,11.500,-,34,-,0,7000,-,0,32,-,-,650,815,1267,27,23,28,417,582,25,"
                       "0,256,1024,4096,-,-,-\n"
                       "2,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-\n");
}

TEST_CASE("Intel dmon preserves units, missing engines and exact RAS counts across adapters") {
  Options opts;
  REQUIRE(parseArgs(opts, {"-s", "iq", "--csv", "-c", "1", "-i", "1,2"}).empty());
  std::ostringstream out, err;
  const auto read = [](unsigned id) {
    GpuTelemetry gpu;
    if (id == 2) {
      gpu.computeUtilPct = 0;
      gpu.source = "level-zero+fdinfo";
      gpu.engineUtilPct["client_ccs"] = 0;
      gpu.euActivePct = 12.5;
      gpu.powerMaxLimitWatts = 300;
      gpu.vramTotalGiB = gpu.vramUsedGiB = 2;
      gpu.memoryReadMBps = 101.25;
      gpu.memoryWriteMBps = 0;
      gpu.xeLinkTxMBps = 500;
      gpu.packageEnergyMilliJoules = 9007199254740993ULL;
      gpu.regulatorTempC = 52;
      gpu.throttleReason = "PL1+thermal";
      gpu.rasErrors["reset_uncorrectable"] = 0;
      gpu.rasErrors["programming_correctable"] = 9007199254740993ULL;
    }
    return gpu;
  };
  REQUIRE(monitor(opts, mixedGpus(), fixedPoll(read), out, err) == 0);
  std::istringstream csv(out.str());
  std::string line;
  REQUIRE(std::getline(csv, line));
  REQUIRE(line.starts_with("gpu,compute[%],render[%],copy[%],enhance[%],3d[%],euact[%],eustall[%],euidle[%],"
                           "memrd[MB/s],memwr[MB/s],membw[%],xerx[MB/s],xetx[MB/s],pkgpwr[W],pkgmj[mJ],"
                           "burst[W],peak[W],board[C],vrtemp[C],reason,engsrc,maxlim[W],free[MiB],reset_cor[count],reset_unc[count]"));
  REQUIRE(std::getline(csv, line));
  REQUIRE(line.starts_with("1,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-,-"));
  REQUIRE(std::getline(csv, line));
  REQUIRE(line.starts_with("2,0.0,-,-,-,-,12.5,-,-,101.2,0.0,-,-,500.0,-,9007199254740993,-,-,-,52,"
                           "PL1+thermal,clients,300.0,0,-,0,9007199254740993,"));
  REQUIRE(!std::getline(csv, line));
}

TEST_CASE("dmon and snapshot agree on idle, missing and inconsistent GPU readings") {
  Options opts;
  REQUIRE(parseArgs(opts, {"-c", "1", "-s", "mt", "--csv"}).empty());
  std::ostringstream out, error;
  auto read = [](unsigned id) {
    GpuTelemetry gpu;
    if (id == 1) return gpu;
    gpu.memActivityPct = 8;
    gpu.vramUsedGiB = id == 0 ? 0 : 9;
    gpu.vramTotalGiB = 8;
    gpu.pcieRxMBps = 1024;
    gpu.pcieTxMBps = 0;
    return gpu;
  };
  REQUIRE(monitor(opts, mixedGpus(), fixedPoll(read), out, error) == 0);
  REQUIRE(out.str() == "gpu,used[MiB],total[MiB],vram[%],rxpci[MiB/s],txpci[MiB/s],pcie[GB/s],est\n"
                       "0,0,8192,0.0,1024.0,0.0,1.074,0\n"
                       "1,-,-,-,-,-,-,-\n"
                       "2,9216,8192,-,1024.0,0.0,1.074,0\n");
  for (unsigned id = 0; id < 3; ++id) {
    aiz::GpuTelemetry gpu;
    static_cast<aiz::GpuSensors&>(gpu) = read(id);
    const auto dev = aiz::gpuSnapshot(gpu);
    REQUIRE(dev.vram_util == dev.mem_util);
    if (id == 0) REQUIRE(dev.vram_util == "0%");
    else REQUIRE(!dev.vram_util);
    if (id == 1) {
      REQUIRE(!dev.memory_activity);
      REQUIRE(!dev.pcie_rx);
    } else {
      REQUIRE(dev.memory_activity == "8%");
      REQUIRE(dev.pcie_rx == "1024.0 MiB/s");
      REQUIRE(dev.pcie_tx == "0.0 MiB/s");
    }
    if (id == 2) {
      REQUIRE(dev.vram_used == "9.0GiB");
      REQUIRE(!dev.vram_free);
    }
  }
}
