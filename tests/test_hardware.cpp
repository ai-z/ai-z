#include "test_framework.h"
#include "../src/aiz/tui/tui_widgets.h"
#include "../src/aiz/hw/amd_specs.h"
#include "../src/aiz/hw/nvidia_specs.h"

#include <aiz/hw/hardware_info.h>

#if defined(AI_Z_PLATFORM_LINUX)
#include "../src/aiz/hw/intel_specs_linux.h"
#include <filesystem>
#include <fstream>
#endif

namespace {

using namespace aiz;

struct HardwareScreen {
  TuiState state;
  Config config;
  HardwareInfo info;
  HardwareView& view = state.hardware;
  Viewport size{80, 24};

  HardwareScreen() {
    applyCommand(state, config, Command::NavHardware);
    info.osPretty = "Example Linux";
    info.kernelVersion = "6.12";
    info.cpuName = "Example 8-Core Processor";
    info.cpuPhysicalCores = "8";
    info.cpuLogicalCores = "16";
    info.cpuCacheL3 = "16384K";
    info.cpuInstructions = "AVX2 AVX-512F";
    info.ramSummary = "31.3 GiB DDR5 (speed: 5200 MT/s, channels: likely >=2)";
    info.gpuDriver = "nvidia 595.112.07";
    info.cudaVersion = "13.2";
    info.vulkanVersion = "1.3.275";
    info.openclVersion = "3.0 (CUDA 13.2.88)";
    info.perGpuLines = {"GPU0: Example GPU", " Memory: 16G", " CUDA Cores: not available",
                        " Max Graphics Clock: 2610 MHz", " Max Power Limit: 165 W",
                        " Max Memory Bandwidth (est.): 280.0 GB/s", " SM: 8.9", " PCIe: 4x@4.0"};
    info.perDiskLines = {"Disk0: NVMe Example 512G"};
    info.perNicLines = {"NIC0: virtio_net"};
    refresh();
  }

  void refresh() {
    state.hardwareLines = info.toLines();
    updateHardwareView(state, info);
  }

  void key(Command command) { applyCommand(state, config, command, size); }

  std::wstring screen() const {
    Frame frame;
    renderFrame(frame, size, state, config, false);
    std::wstring result;
    for (int y = 0; y < frame.height; ++y) {
      for (int x = 0; x < frame.width; ++x) result += frame.at(x, y).ch;
      result += L'\n';
    }
    return result;
  }

  std::wstring lineWith(std::wstring_view needle) const {
    const auto text = screen();
    const auto pos = text.find(needle);
    REQUIRE(pos != text.npos);
    const auto start = text.rfind(L'\n', pos) + 1;
    return text.substr(start, size.width);
  }
};

TEST_CASE("Hardware leads with GPU memory and peak estimates and keeps the complete report") {
  HardwareScreen ui;
  const auto report = ui.state.hardwareLines;
  REQUIRE(ui.screen().find(L"2610 MHz") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"[D] Summary") != std::wstring::npos);
  ui.key(Command::HardwareDetails);
  const auto text = ui.screen();
  REQUIRE(text.find(L"[D] Details") != text.npos);
  REQUIRE(text.find(L"GPU 0") < text.find(L"CPU"));
  REQUIRE(text.find(L"CPU") < text.find(L"System"));
  REQUIRE(ui.lineWith(L"Example GPU").find(L"16 GiB") == text.npos);
  REQUIRE(ui.lineWith(L"VRAM").find(L"16 GiB") != text.npos);
  REQUIRE(text.find(L"4.0 \u00d74") != text.npos);
  REQUIRE(text.find(L"280.0 GB/s (est.)") != text.npos);
  REQUIRE(ui.lineWith(L"CPU").find(L"31.3 GiB") == text.npos);
  REQUIRE(ui.lineWith(L" RAM ").find(L"31.3 GiB DDR5") != text.npos);
  REQUIRE(text.find(L"CUDA support") != text.npos);
  REQUIRE(ui.lineWith(L"Vulkan loader").find(L"1.3.275") != text.npos);
  REQUIRE(ui.lineWith(L"OpenCL platform").find(L"3.0") != text.npos);
  REQUIRE(text.find(L"13.2.88") == text.npos);
  REQUIRE(text.find(L"virtio_net") != text.npos);
  REQUIRE(text.find(L"unavailable") == text.npos);
  REQUIRE(text.find(L"AVX2") == text.npos);
  REQUIRE(text.find(L"Timelines") == text.npos);
  ui.key(Command::HardwareDetails);
  ui.size.height = 45;
  const auto detail = ui.screen();
  REQUIRE(detail.find(L"AVX2") != detail.npos);
  REQUIRE(detail.find(L"16 MiB") != detail.npos);
  REQUIRE(detail.find(L"CUDA 13.2.88") != detail.npos);
  REQUIRE(detail.find(L"5200 MT/s") != detail.npos);
  REQUIRE(detail.find(L"likely >=2") != detail.npos);
  REQUIRE(detail.find(L"2610 MHz") != detail.npos);
  REQUIRE(detail.find(L"CUDA cores") != detail.npos);
  REQUIRE(detail.find(L"unavailable") != detail.npos);
  ui.key(Command::Toggle);
  REQUIRE(ui.screen().find(L"2610 MHz") == text.npos);
  REQUIRE(ui.screen().find(L"VRAM") == text.npos);
  REQUIRE(ui.screen().find(L"16 GiB") == text.npos);
  REQUIRE(ui.state.hardwareLines == report);
  ui.key(Command::Back);
  REQUIRE(ui.state.screen == Screen::Overview);
}

#if defined(AI_Z_PLATFORM_LINUX)
TEST_CASE("Intel hardware fills missing i915 specs from the selected card without a render node") {
  namespace fs = std::filesystem;
  const auto path = fs::temp_directory_path() /
      ("aiz-intel-hw-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  REQUIRE(fs::create_directory(path));
  const auto write = [&](const char* file, const char* value) {
    fs::create_directories((path / file).parent_path());
    std::ofstream(path / file) << value;
  };
  write("device", "0x46d1");
  write("drm/card2/engine/vcs0/class", "2");
  write("drm/card2/engine/vcs1/class", "2");
  write("drm/card2/engine/rcs0/class", "0");
  write("drm/card2/gt/gt0/rps_RP0_freq_mhz", "750");
  write("drm/card2/gt_RPn_freq_mhz", "200");
  write("drm/card0/engine/bcs0/class", "1");
  LinuxGpuDevice device;
  device.sysfsDevicePath = path.string();
  device.drmCard = "card2";
  device.driver = "i915";
  std::vector<std::string> specs{" Max Graphics Clock: 900 MHz"};
  hw::appendIntelLinuxSpecs(specs, device);
  fs::remove_all(path);
  REQUIRE((specs == std::vector<std::string>{
      " Max Graphics Clock: 900 MHz", " Device ID: 0x46d1", " Engines: 1 render, 2 video",
      " Min Graphics Clock: 200 MHz"}));
}
#endif

TEST_CASE("Intel GPU summary shows execution units, engines and shared memory") {
  HardwareScreen ui;
  ui.info.perGpuLines = {"GPU0: Intel UHD Graphics", " Execution units: 24", " Memory regions: Shared system RAM",
                         " Engines: 1 render, 1 copy, 1 video", " Device ID: 0x46d1"};
  ui.refresh();
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.lineWith(L"Execution units").find(L"24") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"Memory regions").find(L"Shared system RAM") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"Engines").find(L"1 render") != std::wstring::npos);
}

TEST_CASE("Hardware shows AMD compute, cache and memory specs in Summary and board details in Details") {
  HardwareScreen ui;
  ui.size.height = 45;
  ui.info.perGpuLines = {"GPU0: Radeon", " Memory: 31.9 GiB"};
  hw::AmdSpecs gpu;
  gpu.architecture = "gfx1201";
  gpu.deviceType = "Discrete";
  gpu.computeUnits = 64;
  gpu.memoryType = "GDDR6";
  gpu.memoryVendor = "Samsung";
  gpu.memoryBusBits = 256;
  gpu.maxBandwidthGBps = 640;
  gpu.l2KiB = 8192;
  gpu.l3KiB = 65536;
  gpu.link = AmdPcieLink{16, 4};
  gpu.maxLink = AmdPcieLink{16, 5};
  gpu.graphicsMaxMHz = 2350;
  gpu.vbios = "113-EXAMPLE";
  gpu.av1 = "Encode + decode";
  hw::appendAmdSpecs(ui.info.perGpuLines, gpu);
  ui.refresh();
  REQUIRE(ui.lineWith(L"Memory vendor").find(L"Samsung") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"2350 MHz") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"113-EXAMPLE") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"AV1").find(L"Encode + decode") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"Peak bandwidth").find(L"640 GB/s") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"Peak bandwidth").find(L"est.") == std::wstring::npos);
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.lineWith(L"Architecture").find(L"gfx1201") != std::wstring::npos);
  REQUIRE(std::any_of(ui.view.sections[0].fields.begin(), ui.view.sections[0].fields.end(), [](const auto& field) {
    return field.label == L"Device type" && field.value == L"Discrete";
  }));
  REQUIRE(ui.lineWith(L"Compute units").find(L"64") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"Memory type").find(L"GDDR6") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"L2 cache").find(L"8 MiB") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"L3 cache").find(L"64 MiB") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"PCIe link").find(L"4.0 \u00d716 (max 5.0 \u00d716)") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"CUDA cores") == std::wstring::npos);
  REQUIRE(ui.screen().find(L"Samsung") == std::wstring::npos);
}

TEST_CASE("GPU hardware separates native Tensor Core formats from actual emulated tests") {
  HardwareScreen ui;
  ui.info.perGpuLines.clear();
  hw::NvidiaSpecs gpu{"NVIDIA GeForce RTX 4060 Ti"};
  gpu.major = 8;
  gpu.minor = 9;
  gpu.cores = 4352;
  gpu.transferMaxMTs = 18002;
  gpu.linkGen = gpu.maxLinkGen = 4;
  gpu.linkWidth = 4;
  gpu.maxLinkWidth = 8;
  hw::appendNvidiaSpecs(ui.info.perGpuLines, 0, gpu);
  ui.info.perGpuLines.push_back(" GPU revision: A1");
  ui.refresh();
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.view.sections[1].label == L"CPU");
  REQUIRE(ui.lineWith(L"CUDA cores").find(L"4,352") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"PCIe link").find(L"4.0 \u00d74 (max \u00d78)") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"AI capabilities") == std::wstring::npos);
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.screen().find(L"TF32 FP16 BF16 FP8 INT8 INT4") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"GPU revision") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"18.0 Gb/s") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"18002 MT/s") == std::wstring::npos);
  REQUIRE(ui.screen().find(L"Emulated tests") == std::wstring::npos);
  struct Test final : IBenchmark {
    std::string name() const override { return "CUDA INT4"; }
    bool isAvailable() const override { return true; }
    BenchResult run() override { return {}; }
  };
  auto& device = ui.state.benchmarks.devices.emplace_back(BenchDevice{"GPU 0", gpu.name, {}});
  auto& entry = device.tests.emplace_back(BenchSpec{BenchMetric::Int4, "CUDA", std::make_unique<Test>()});
  entry.result = BenchResult{true, "emulated", 1.0, std::nullopt, true};
  REQUIRE(ui.lineWith(L"Emulated tests").find(L"CUDA INT4") != std::wstring::npos);
  entry.result->emulated = false;
  REQUIRE(ui.screen().find(L"Emulated tests") == std::wstring::npos);
  entry.result->emulated = true;
  device.label = "GPU 1";
  REQUIRE(ui.screen().find(L"Emulated tests") == std::wstring::npos);
}

TEST_CASE("Hardware folds independent devices and preserves selection on refresh") {
  HardwareScreen ui;
  ui.info.perGpuLines.insert(ui.info.perGpuLines.end(),
                             {"GPU1: Other GPU", " Memory: 8.0 GiB (Shared)", " PCIe: 8x@Gen3",
                              " Driver: amdgpu", " PCI address: 0000:02:00.0", " Extra: retained"});
  ui.info.perNpuLines = {"NPU0: Example NPU", " Device ID: 0x1234", " Peak Performance: 40 TOPS (INT8)"};
  ui.refresh();
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.lineWith(L"Shared memory").find(L"8.0 GiB") != std::wstring::npos);
  ui.key(Command::Down);
  ui.key(Command::Left);
  ui.key(Command::Left);
  auto text = ui.screen();
  REQUIRE(text.find(L"8.0 GiB") == text.npos);
  REQUIRE(text.find(L"amdgpu") == text.npos);
  REQUIRE(text.find(L"4.0 \u00d74") != text.npos);
  REQUIRE(text.find(L"40 TOPS") != text.npos);
  ui.key(Command::Down);
  ui.key(Command::Down);
  ui.info.perNpuLines.clear();
  ui.refresh();
  REQUIRE(ui.view.sections[ui.view.selected].label == L"CPU");
  ui.key(Command::Up);
  REQUIRE(ui.view.sections[ui.view.selected].collapsed);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"Gen3 \u00d78") != text.npos);
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.screen().find(L"0000:02:00.0") != text.npos);
  REQUIRE(ui.screen().find(L"retained") != text.npos);
}

TEST_CASE("Hardware handles a missing GPU, fallback device names and Windows diagnostics") {
  HardwareScreen ui;
  ui.info.perGpuLines.clear();
  ui.info.gpuName = "--";
  ui.info.perNicLines.clear();
  ui.info.perDiskLines.clear();
  ui.refresh();
  REQUIRE(ui.view.sections.front().label == L"CPU");
  REQUIRE(ui.screen().find(L"Storage") == std::wstring::npos);
  ui.info.gpuName = "Fallback adapter";
  ui.info.vramSummary = "12.0 GiB";
  ui.refresh();
  ui.state.hardwareLines.push_back("ADLX: unavailable (missing driver)");
  updateHardwareView(ui.state, ui.info);
  REQUIRE(ui.lineWith(L"VRAM").find(L"12.0 GiB") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"missing driver") != std::wstring::npos);
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.screen().find(L"missing driver") == std::wstring::npos);
}

TEST_CASE("Hardware paging reaches the last rows even with less than one page of overflow") {
  HardwareScreen ui;
  ui.key(Command::HardwareDetails);
  ui.size = {80, 15};
  REQUIRE(ui.screen().find(L"virtio_net") == std::wstring::npos);
  ui.key(Command::HardwarePageDown);
  REQUIRE(ui.screen().find(L"virtio_net") != std::wstring::npos);
  ui.key(Command::HardwarePageUp);
  REQUIRE(ui.screen().find(L"Example GPU") != std::wstring::npos);
  ui.size = {45, 15};
  const auto small = ui.screen();
  REQUIRE(small.find(L"Example GPU") != small.npos);
  REQUIRE(ui.lineWith(L"VRAM").find(L"16 GiB") != small.npos);
  REQUIRE(small.find(L"280.0 GB/s (est.)") != small.npos);
}

TEST_CASE("Wide hardware columns align stats and keep focus and folds across a resize") {
  HardwareScreen ui;
  for (int width : {96, 121, 220}) {
    ui.size = {width, 24};
    const auto titles = ui.lineWith(L"Example GPU");
    REQUIRE(titles.find(L"CPU") != titles.npos);
    REQUIRE(titles.find(L"GiB") == titles.npos);
    const auto memory = ui.lineWith(L"VRAM");
    REQUIRE(memory.find(L"16 GiB") != memory.npos);
    REQUIRE(memory.find(L"31.3 GiB DDR5") != memory.npos);
    REQUIRE(memory.find(L" RAM ") - memory.find(L"VRAM") < 65);
    REQUIRE(ui.lineWith(L"System").find(L"Storage & network") != memory.npos);
  }
  ui.key(Command::Right);
  ui.key(Command::Toggle);
  REQUIRE(ui.view.sections[1].collapsed);
  REQUIRE(ui.screen().find(L"31.3 GiB") == std::wstring::npos);
  REQUIRE(ui.screen().find(L"16 GiB") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.view.sections[ui.view.selected].label == L"I/O");
  ui.key(Command::Left);
  REQUIRE(ui.view.sections[ui.view.selected].label == L"System");
  ui.size = {95, 24};
  REQUIRE(ui.lineWith(L"Example GPU").find(L"CPU") == std::wstring::npos);
  ui.key(Command::Up);
  REQUIRE(ui.view.sections[ui.view.selected].label == L"CPU");
  ui.key(Command::Right);
  REQUIRE(ui.screen().find(L"31.3 GiB") != std::wstring::npos);
}

TEST_CASE("Wide hardware rows use the taller column for paging and allow an unpaired section") {
  HardwareScreen ui;
  ui.size = {100, 9};
  ui.info.cpuInstructions = std::string(360, 'X') + " LAST-ISA";
  ui.info.perDiskLines.clear();
  ui.info.perNicLines.clear();
  ui.refresh();
  ui.key(Command::Right);
  ui.key(Command::Down);
  REQUIRE(ui.lineWith(L"AI-Z").find(L"GPU 0") != std::wstring::npos);
  REQUIRE(ui.lineWith(L"AI-Z").find(L"CPU") != std::wstring::npos);
  const int first = ui.view.scroll;
  ui.key(Command::Left);
  REQUIRE(ui.view.scroll == first);
  ui.key(Command::Right);
  std::wstring pages;
  for (int i = 0; i < 10; ++i) {
    pages += ui.screen();
    ui.key(Command::HardwarePageDown);
  }
  REQUIRE(pages.find(L"LAST-ISA") < pages.find(L"Example Linux"));
  REQUIRE(pages.find(L"Example Linux") != pages.npos);
  REQUIRE(ui.view.sections[ui.view.selected].label == L"System");
  ui.key(Command::Right);
  REQUIRE(ui.view.sections[ui.view.selected].label == L"System");
  for (int i = 0; i < 10; ++i) ui.key(Command::HardwarePageUp);
  REQUIRE(ui.lineWith(L"Example GPU").find(L"CPU") != pages.npos);
}

TEST_CASE("Long names, instruction sets and device lists remain reachable on small screens") {
  HardwareScreen ui;
  ui.size = {38, 8};
  ui.info.cpuInstructions = std::string(240, 'A') + " AVX-512CD";
  ui.info.perGpuLines.front() = "GPU0: Graphics adapter with a long name Model-X";
  for (int i = 1; i <= 20; ++i)
    ui.info.perDiskLines.push_back("Disk" + std::to_string(i) + ": NVMe Unit-" + std::to_string(i));
  ui.refresh();
  std::wstring all;
  for (int i = 0; i < 80; ++i) {
    all += ui.screen();
    ui.key(Command::Down);
  }
  REQUIRE(all.find(L"Model-X") != all.npos);
  REQUIRE(all.find(L"AVX-512CD") != all.npos);
  REQUIRE(all.find(L"Unit-20") != all.npos);
  REQUIRE(ui.screen().find(L"virtio_net") != all.npos);
  for (int i = 0; i < 20; ++i) ui.key(Command::HardwarePageUp);
  REQUIRE(ui.screen().find(L"GPU 0") != all.npos);
  for (int i = 0; i < 20; ++i) ui.key(Command::HardwarePageDown);
  REQUIRE(ui.screen().find(L"virtio_net") != all.npos);
  ui.size = {120, 40};
  ui.key(Command::HardwareDetails);
  REQUIRE(ui.screen().find(L"Unit-20") != all.npos);
  ui.size = {1, 1};
  REQUIRE(ui.screen().size() == 2);
}

}  // namespace

TEST_CASE("Hardware text preserves driver status and the original device sections without probing") {
  HardwareInfo hw;
  hw.driverDetails = {"ADLX: fixture", "IGCL: fixture"};
  hw.perGpuLines = {"GPU0: Example", " Driver: test"};
  hw.perNpuLines = {"NPU0: Example"};
  hw.perNicLines = {"NIC0: Example"};
  hw.perDiskLines = {"Disk0: Example"};
  const auto lines = hw.toLines();
  REQUIRE(lines[4] == "NVML: --");
  REQUIRE(lines[5] == "ADLX: fixture");
  REQUIRE(lines[6] == "IGCL: fixture");
  REQUIRE(lines[7] == "ROCm: --");
  REQUIRE(lines[lines.size() - 7] == "GPU0: Example");
  REQUIRE(lines[lines.size() - 4] == "NPU0: Example");
  REQUIRE(lines.back() == "Disk0: Example");
  REQUIRE(hw.toLines() == lines);
}
