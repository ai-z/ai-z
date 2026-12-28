#include "monitor_fixture.h"

TEST_CASE("Activity follows the selected GPU and poll for PCIe generation, lanes and both directions") {
  Monitor ui;
  ui.devices(2);
  ui.cfg.showPcieRx = ui.cfg.showPcieTx = false;
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[1];
  gpu.pcieLinkGen = 4;
  gpu.pcieLinkWidth = 8;
  gpu.pcieRxMBps = 12.5;
  gpu.pcieTxMBps = 0;
  gpu.smActivePct = 67;
  ui.sample(0);
  gpu.pcieLinkGen = 1;
  gpu.pcieLinkWidth = 4;
  gpu.pcieRxMBps = 128;
  gpu.pcieTxMBps = 1024;
  gpu.pcieEstimated = true;
  ui.sample(1);
  ui.key(Command::ViewTimelines);
  ui.key(Command::CycleGpu);
  ui.key(Command::CycleGpu);
  const auto current = ui.screen();
  REQUIRE(current.find(L"GPU 0") == std::wstring::npos);
  REQUIRE(sameRow(current, L"PCIe", L"Gen1 x4"));
  REQUIRE(sameRow(current, L"RX", L"~128 MiB/s"));
  REQUIRE(sameRow(current, L"TX", L"~1.1 GB/s"));
  REQUIRE(current.find(L"┄┄┄┄") != std::wstring::npos);
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  const auto past = ui.screen();
  REQUIRE(sameRow(past, L"PCIe", L"Gen4 x8"));
  REQUIRE(sameRow(past, L"RX", L"12.5 MiB/s"));
  REQUIRE(sameRow(past, L"TX", L"0.0 MiB/s"));
  REQUIRE(past.find(L"~") == std::wstring::npos);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"Gen4 x8") != std::wstring::npos);
}

TEST_CASE("Paused activity ignores invalid PCIe history without falling back to the live link") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieLinkGen = 4;
  gpu.pcieLinkWidth = 8;
  ui.sample(0);
  auto& history = ui.state.customHistory.gpus[0];
  history.pcieGen.push(-1);
  history.pcieWidth.push(8.5);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"Gen4 x8"));
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"N/A"));
}

TEST_CASE("Activity keeps PCIe totals distinct from unavailable and narrow directional readings") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieRxMBps.reset();
  gpu.pcieCombinedGBps = 12.5;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto combined = ui.screen();
  REQUIRE(combined.find(L"RX+TX") != std::wstring::npos);
  REQUIRE(combined.find(L"12.5 GB/s") != std::wstring::npos);
  REQUIRE(combined.find(L"105") == std::wstring::npos);
  gpu.pcieCombinedGBps.reset();
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"RX", L"N/A"));
  REQUIRE(sameRow(ui.screen(), L"TX", L"N/A"));
  ui.size = {42, 16};
  gpu.pcieRxMBps = 20000;
  gpu.pcieTxMBps = 30000;
  gpu.pcieLinkGen = 5;
  gpu.pcieLinkWidth = 16;
  ui.sample(2);
  const auto narrow = ui.screen();
  REQUIRE(narrow.find(L"Gen5 x16") != std::wstring::npos);
  REQUIRE(sameRow(narrow, L"RX", L"21.0GB/s"));
  REQUIRE(sameRow(narrow, L"TX", L"31.5GB/s"));
}

TEST_CASE("Activity keeps one plot on unsupported GPUs and two on supported GPUs") {
  Monitor ui;
  ui.devices(2);
  ui.size = {80, 13};  // Four rows for GPU 0 and five for GPU 1.
  ui.state.latest.gpus[1].smActivePct = 50;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"10%"));
  REQUIRE(sameRow(text, L"SM", L"N/A"));
  REQUIRE(sameRow(text, L"SM", L"50%"));
  REQUIRE(ui.dots(79, 9, 2) == 4);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"GPU 1") == std::wstring::npos);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"GPU 0") == std::wstring::npos);
  REQUIRE(sameRow(ui.screen(), L"SM", L"50%"));
}

TEST_CASE("Activity distinguishes unavailable SM counters, zero load and missing polls") {
  Monitor ui;
  ui.devices(1);
  ui.cfg.showCpu = false;
  ui.size = {93, 9};  // 61 plot columns, one per second including the endpoints.
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct = 50;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"SM", L"N/A"));
  REQUIRE(ui.dots(92) == 8);  // Usage takes all four rows.
  gpu.smActivePct = 0;
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"SM", L"0%"));
  REQUIRE(ui.dots(92, 3, 2) == 4);
  REQUIRE(ui.frame.at(92, 6).ch == L'·');
  gpu.smActivePct = 25;
  ui.sample(2);
  gpu.smActivePct.reset();
  gpu.tempC = 80;
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"SM", L"N/A"));
  REQUIRE(ui.frame.at(92, 6).ch == L' ');
  REQUIRE(ui.dots(91, 5, 2) == 2);
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  const auto paused = ui.screen();
  REQUIRE(sameRow(paused, L"SM", L"25%"));
  REQUIRE(sameRow(paused, L"Temp", L"40C"));
  REQUIRE(paused.find(L"80C") == std::wstring::npos);
}

TEST_CASE("GPU usage extends to the busier PCIe direction on a shared percentage scale") {
  for (const auto style : {TimelineGraphStyle::Braille, TimelineGraphStyle::Smooth, TimelineGraphStyle::Block}) {
    Monitor ui;
    ui.size = {93, 9};
    ui.cfg.timelineGraphStyle = style;
    ui.cfg.colorTheme = ColorTheme::Colorful;
    ui.devices(1);
    auto& gpu = ui.state.latest.gpus[0];
    gpu.utilPct = 25;
    gpu.pcieLinkGen = 1;
    gpu.pcieLinkWidth = 4;  // 1 GB/s each way, reported rates use MiB/s.
    gpu.pcieRxMBps = 500000000.0 / (1 << 20);
    gpu.pcieTxMBps = 750000000.0 / (1 << 20);
    ui.sample(0);
    ui.key(Command::ViewTimelines);
    const auto text = ui.screen();
    REQUIRE(sameRow(text, L"Usage", L"25%"));
    REQUIRE(sameRow(text, L"PCIe", L"75%"));
    REQUIRE(ui.frame.at(92, 3).ch == L' ');
    for (int y = 4; y <= 6; ++y) {
      REQUIRE(ui.frame.at(92, y).ch != L' ');
      REQUIRE(ui.frame.at(92, y).style == static_cast<std::uint16_t>(y == 6 ? Style::Gpu : Style::Warning));
    }
    ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showPcieRx = false;
    ui.cfg.showGpuTemp = ui.cfg.showGpuPower = ui.cfg.showVram = false;
    ui.size = {97, 10};
    ui.key(Command::CyclePreset);
    const auto saved = ui.screen();
    REQUIRE(sameRow(saved, L"PCIe", L"75.0 %"));
    REQUIRE(sameRow(saved, L"Avg 25.0", L"Peak 30s 25.0"));
    REQUIRE(ui.frame.at(96, 4).style == static_cast<std::uint16_t>(Style::Warning));
    ui.cfg.showPcieOverlay = false;
    REQUIRE(!sameRow(ui.screen(), L"PCIe", L"75.0 %"));
    REQUIRE(ui.frame.at(96, 4).ch == L' ');
    ui.cfg.showPcieOverlay = true;
    ui.cfg.compactGraphs = true;
    ui.size = {80, 7};
    REQUIRE(sameRow(ui.screen(), L"Usage 25%", L"PCIe 75%"));
    ui.key(Command::ViewCustom);
    REQUIRE(ui.screen().find(L"75%") == text.npos);
  }
}

TEST_CASE("PCIe overlay uses each poll's link capacity through aggregation, pause and zoom") {
  Monitor ui;
  ui.size = {93, 9};
  ui.devices(1);
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct = 0;
  gpu.pcieLinkGen = 1;
  gpu.pcieLinkWidth = 4;
  gpu.pcieRxMBps = 1e9 / (1 << 20);
  gpu.pcieTxMBps = 0;
  gpu.pcieEstimated = true;
  ui.sampleMs(0);
  gpu.utilPct = 25;
  gpu.pcieLinkGen = 2;
  gpu.pcieEstimated = false;
  ui.sampleMs(500);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"50%"));
  REQUIRE(ui.dots(92) == 16);
  ui.cfg.timelineAgg = TimelineAgg::Avg;
  ui.screen();
  REQUIRE(ui.dots(92) == 12);
  ui.key(Command::Toggle);
  gpu.pcieLinkWidth = 8;
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"50%"));
  REQUIRE(ui.dots(92) == 8);
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"~100%"));
  REQUIRE(ui.dots(92) == 16);
  ui.key(Command::ZoomIn);
  ui.screen();
  REQUIRE(ui.dots(91) == 16);
  REQUIRE(ui.dots(92) == 8);
  REQUIRE(ui.frame.at(91, 6).style == static_cast<std::uint16_t>(Style::Warning));
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"25%"));
}

TEST_CASE("PCIe overlay preserves gaps, idle and combined-only samples without borrowing host totals") {
  Monitor ui;
  ui.size = {93, 9};
  ui.devices(1);
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieRxMBps.reset();
  gpu.pcieLinkGen = 1;
  gpu.pcieLinkWidth = 4;
  gpu.utilPct = 25;
  ui.state.latest.pcieRx = Sample{1000, "MiB/s", "pdh"};
  ui.sample(0);
  gpu.pcieCombinedGBps = 1.5;
  ui.sample(1);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"~75%"));
  gpu.utilPct.reset();
  ui.sample(2);
  gpu.utilPct = 0;
  gpu.pcieCombinedGBps.reset();
  gpu.pcieRxMBps = 0.25;
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"<1%"));
  gpu.utilPct = 75;
  gpu.pcieRxMBps = 20;
  ui.sample(4);
  gpu.utilPct = 25;
  gpu.pcieLinkWidth.reset();
  gpu.pcieRxMBps = 1000;
  ui.sample(5);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"N/A"));
  REQUIRE(ui.dots(87) == 4);
  REQUIRE(ui.dots(88) == 12);
  REQUIRE(ui.frame.at(89, 6).ch == L' ');
  REQUIRE(ui.frame.at(90, 6).ch == L'·');
  REQUIRE(ui.dots(91) == 12);
  REQUIRE(ui.dots(92) == 4);
}

TEST_CASE("Compact GPU timelines keep PCIe spikes on their own adapter and off SM activity") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(4);
  for (auto& gpu : ui.state.latest.gpus) {
    gpu.utilPct = 50;
    gpu.smActivePct = 25;
    gpu.pcieLinkGen = 1;
    gpu.pcieLinkWidth = 4;
    gpu.pcieTxMBps = 0;
  }
  ui.state.latest.gpus[1].pcieTxMBps = 1200;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(text.find(L"PCIe 100%") != text.npos);
  REQUIRE(text.find(L"VRAM") != text.npos);
  for (int i = 0; i < 4; ++i) {
    const int top = 3 + i * 5;
    REQUIRE(ui.dots(79, top, 2) == (i == 1 ? 8 : 4));
    REQUIRE(ui.dots(79, top + 2, 2) == 2);
  }
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"PCIe 100%") == text.npos);
  ui.key(Command::CycleGpu);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"100%"));
}

TEST_CASE("Timelines extend the CPU bar to the hottest core on one percentage scale") {
  for (const auto style : {TimelineGraphStyle::Braille, TimelineGraphStyle::Smooth, TimelineGraphStyle::Block}) {
    Monitor ui;
    ui.size = {93, 10};  // Four rows of history, one second per column.
    ui.cfg.timelineGraphStyle = style;
    ui.cfg.colorTheme = ColorTheme::Colorful;
    ui.key(Command::ViewTimelines);
    auto& live = ui.state.latest;
    live.cpu = Sample{25, "%", ""};
    live.cpuMax = Sample{75, "%", ""};
    ui.sample(0);
    const auto text = ui.screen();
    REQUIRE(sameRow(text, L"Usage", L"25.0 %"));
    REQUIRE(sameRow(text, L"Hottest Core", L"75.0 %"));
    REQUIRE(sameRow(text, L"Avg 25.0", L"Peak 30s 25.0"));
    REQUIRE(text.find(L"├╴") == text.rfind(L"├╴"));
    REQUIRE(ui.frame.at(30, 3).ch == L'├');
    REQUIRE(ui.frame.at(2, 4).style == static_cast<std::uint16_t>(Style::Warning));
    REQUIRE(ui.frame.at(92, 3).ch == L' ');
    for (int y = 4; y <= 6; ++y) {
      REQUIRE(ui.frame.at(92, y).ch != L' ');
      REQUIRE(ui.frame.at(92, y).style == static_cast<std::uint16_t>(y == 6 ? Style::Cpu : Style::Warning));
    }
    ui.key(Command::CyclePreset);
    REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"75.0 %"));
    REQUIRE(ui.frame.at(92, 4).style == static_cast<std::uint16_t>(Style::Warning));
    ui.cfg.showCpuHot = false;
    REQUIRE(ui.screen().find(L"Hottest Core") == text.npos);
    REQUIRE(ui.frame.at(92, 5).ch == L' ');
    REQUIRE(ui.frame.at(92, 6).style == static_cast<std::uint16_t>(Style::Cpu));
    ui.cfg.showCpuHot = true;
    ui.cfg.showCpu = false;
    REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"75.0 %"));
    REQUIRE(ui.frame.at(92, 3).ch == L' ');
    REQUIRE(ui.frame.at(92, 4).ch != L' ');
  }
}

TEST_CASE("A compact CPU timeline retains both readings on its single line") {
  Monitor ui;
  ui.size = {80, 7};
  ui.cfg.compactGraphs = true;
  ui.state.latest.cpu = Sample{25, "%", ""};
  ui.state.latest.cpuMax = Sample{80, "%", ""};
  ui.sample(0);
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Usage 25%", L"Hot 80%"));
}

TEST_CASE("CPU and hottest core share time buckets, zoom and the exact frozen poll") {
  Monitor ui;
  ui.size = {93, 10};
  ui.key(Command::ViewTimelines);
  auto& live = ui.state.latest;
  live.cpu = Sample{0, "%", ""};
  live.cpuMax = Sample{100, "%", ""};
  ui.sampleMs(0);
  live.cpu = live.cpuMax = Sample{50, "%", ""};
  ui.sampleMs(500);
  ui.cfg.timelineAgg = TimelineAgg::Max;
  ui.screen();
  const auto red = static_cast<std::uint16_t>(Style::Warning);
  REQUIRE(ui.dots(92) == 16);
  REQUIRE(ui.frame.at(92, 4).style == red);
  REQUIRE(ui.frame.at(92, 5).style != red);
  ui.cfg.timelineAgg = TimelineAgg::Avg;
  ui.screen();
  REQUIRE(ui.dots(92) == 12);
  REQUIRE(ui.frame.at(92, 5).style == red);
  REQUIRE(ui.frame.at(92, 6).style != red);
  ui.key(Command::Toggle);
  live.cpuMax = Sample{80, "%", ""};
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"50.0 %"));
  REQUIRE(ui.dots(92) == 8);
  REQUIRE(ui.frame.at(92, 5).style != red);
  ui.key(Command::Left);
  const auto earlier = ui.screen();
  REQUIRE(sameRow(earlier, L"Usage", L"0.0 %"));
  REQUIRE(sameRow(earlier, L"Hottest Core", L"100.0 %"));
  REQUIRE(ui.dots(92) == 16);
  REQUIRE(ui.frame.at(92, 6).style == red);
  ui.key(Command::ZoomIn);
  ui.screen();
  REQUIRE(ui.dots(91) == 16);
  REQUIRE(ui.dots(92) == 8);
  REQUIRE(ui.frame.at(91, 6).style == red);
  REQUIRE(ui.frame.at(92, 6).style != red);
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"80.0 %"));
}

TEST_CASE("Hottest core never fills a CPU gap or shortens the CPU bar") {
  Monitor ui;
  ui.size = {93, 10};
  ui.key(Command::ViewTimelines);
  auto& live = ui.state.latest;
  live.cpuMax = Sample{100, "%", ""};
  ui.sample(0);
  live.cpu = Sample{75, "%", ""};
  live.cpuMax = Sample{50, "%", ""};
  ui.sample(1);
  live.cpu = Sample{0, "%", ""};
  live.cpuMax = Sample{0, "%", ""};
  ui.sample(2);
  live.cpu = Sample{25, "%", ""};
  live.cpuMax.reset();
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"N/A"));
  REQUIRE(ui.frame.at(89, 6).ch == L' ');
  REQUIRE(ui.dots(90) == 12);
  REQUIRE(ui.frame.at(91, 6).ch == L'·');
  REQUIRE(ui.dots(92) == 4);
  for (int x = 89; x <= 92; ++x)
    for (int y = 3; y <= 6; ++y)
      REQUIRE(ui.frame.at(x, y).style != static_cast<std::uint16_t>(Style::Warning));
}

TEST_CASE("Timelines put each device in one box and align the ruler, charts and inspection cursor") {
  Monitor ui;
  ui.size = {100, 24};
  ui.devices(1);
  ui.state.cpuDevice = "CPU model";
  ui.state.gpuDeviceNames[0] = "Board model";
  ui.state.latest.cpu = Sample{30, "%", ""};
  ui.state.latest.cpuMax = Sample{50, "%", ""};
  ui.sample(0);
  ui.openSaved();
  const auto text = ui.screen();
  REQUIRE(text.find(L"╭▾ CPU  CPU model") < text.find(L"╭▾ GPU 0  Board model"));
  REQUIRE(text.find(L"╭▾ GPU 0  Board model") != std::wstring::npos);
  REQUIRE(text.find(L"GPU 0") == text.rfind(L"GPU 0"));
  REQUIRE(ui.frame.at(36, 1).ch == L'-');
  REQUIRE(ui.frame.at(99, 1).ch == L'w');
  int readings = 0;
  for (int y = 2; y < ui.size.height - 2; ++y) {
    const bool marker = ui.frame.at(34, y).ch == L'├';
    REQUIRE(ui.frame.at(35, y).ch == (marker ? L'╴' : L' '));
    if (ui.frame.at(0, y).ch == L'│' && !marker) REQUIRE(ui.frame.at(34, y).ch == L'│');
    if (ui.frame.at(99, y).ch != L' ') ++readings;
  }
  REQUIRE(readings >= 7);
  ui.key(Command::Toggle);
  ui.screen();
  REQUIRE(ui.frame.at(99, 1).style == static_cast<std::uint16_t>(Style::FooterActive));
  REQUIRE(ui.frame.at(99, 3).style == static_cast<std::uint16_t>(Style::FooterActive));
  REQUIRE(ui.frame.at(34, 3).ch == L'├');
}

TEST_CASE("Timeline folds follow device identity across filters and presets without affecting pause") {
  Monitor ui;
  ui.devices(2);
  ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showPcieRx = false;
  ui.sample(0);
  ui.sample(1);
  ui.openSaved();
  ui.key(Command::Down);
  ui.key(Command::Activate);
  auto text = ui.screen();
  REQUIRE(text.find(L"▾ GPU 0") != std::wstring::npos);
  REQUIRE(text.find(L"▸ GPU 1") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Power", L"160.0 W"));
  REQUIRE(text.find(L"130.0 W") == std::wstring::npos);
  REQUIRE(!ui.state.frozen);
  REQUIRE(!ui.state.selectedGpu());
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"GPU 1") == std::wstring::npos);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::Right);
  REQUIRE(sameRow(ui.screen(), L"Power", L"130.0 W"));
  ui.key(Command::Left);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  REQUIRE(ui.state.cursorAgo == 1);
  ui.key(Command::Right);
  REQUIRE(ui.state.cursorAgo == 0);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.state.frozen);
  REQUIRE(ui.screen().find(L"▾ GPU 1") != std::wstring::npos);
}

TEST_CASE("Short terminals scroll inside a large timeline device and recover when resized") {
  Monitor ui;
  ui.devices(1);
  ui.cfg.showCpu = ui.cfg.showCpuHot = false;
  ui.cfg.showGpuClock = ui.cfg.showGpuMemClock = true;
  ui.size = {80, 12};
  ui.openSaved();
  REQUIRE(ui.screen().find(L"1–3/7") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.screen().find(L"2–4/7") != std::wstring::npos);
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"Mem clock") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  REQUIRE(ui.screen().find(L"2–4/7") != std::wstring::npos);
  ui.size = {120, 36};
  const auto full = ui.screen();
  REQUIRE(full.find(L"Usage") != std::wstring::npos);
  REQUIRE(full.find(L"Mem clock") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"Usage") == std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen() == full);
}

TEST_CASE("Timelines use elapsed time, preserve gaps and freeze the same poll on every chart") {
  Monitor ui;
  ui.size = {97, 16};  // 36 columns for the device and 61 for history.
  ui.openSaved();
  ui.cfg.showCpuHot = false;
  ui.cfg.showRam = true;
  auto poll = [&](int second, double percent) {
    ui.state.latest.cpu = Sample{percent, "%", ""};
    ui.state.latest.ramPct = Sample{percent + 1, "%", ""};
    ui.sample(second);
  };
  poll(0, 90);
  poll(38, 0);
  ui.state.latest.cpu.reset();
  ui.state.latest.ramPct = Sample{12, "%", ""};
  ui.sample(39);
  poll(40, 30);
  auto text = ui.screen();
  REQUIRE(text.find(L"-60s") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Usage", L"30.0 %"));
  REQUIRE(sameRow(text, L"Avg 40.0", L"Peak 30s 30.0"));
  // One second per column. The zero sits on the baseline, followed by a gap.
  REQUIRE(ui.frame.at(94, 6).ch == L'·');
  REQUIRE(ui.frame.at(95, 6).ch == L' ');
  ui.key(Command::Toggle);
  poll(41, 99);
  ui.key(Command::Left);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"N/A"));
  REQUIRE(sameRow(text, L"RAM", L"12.0 %"));
  REQUIRE(ui.frame.at(95, 3).ch == L'│');
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"0.0 %"));
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"90.0 %"));
  ui.key(Command::ZoomIn);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"0.0 %"));
  REQUIRE(text.find(L"Avg 15.0") != std::wstring::npos);
  REQUIRE(text.find(L"-30s") != std::wstring::npos);
  ui.key(Command::Right);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"N/A"));
  ui.key(Command::ZoomOut);
  ui.key(Command::ZoomOut);
  REQUIRE(ui.screen().find(L"-300s") != std::wstring::npos);
  ui.key(Command::ResetZoom);
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"99.0 %"));
  REQUIRE(ui.cfg.refreshMs == 500);
  REQUIRE(ui.cfg.timelineSamples == 120);
}

TEST_CASE("Timelines scale steady GPU readings independently of the visible peak") {
  Monitor ui;
  ui.devices(1);
  ui.size = {218, 25};  // Four 182 × 4 charts with three divider rows.
  ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showGpu = ui.cfg.showVram = ui.cfg.showPcieRx = false;
  ui.cfg.showGpuClock = ui.cfg.showGpuMemClock = true;
  ui.openSaved();
  auto& gpu = ui.state.latest.gpus.front();
  gpu.watts = 36;
  gpu.tempC = 59;
  gpu.gpuClockMHz = 2610;
  gpu.memClockMHz = 8751;
  for (int i = 0; i <= 120; ++i) ui.sampleMs(i * 500);
  REQUIRE(ui.screen().find(L"Scale 0–300 W") != std::wstring::npos);
  REQUIRE(ui.dots(217) == 2);
  REQUIRE(ui.dots(217, 8) == 9);
  REQUIRE(ui.dots(217, 13) == 14);
  REQUIRE(ui.dots(217, 18) == 10);
  for (int y : {7, 12, 17})
    for (int x = 36; x < 218; ++x) REQUIRE(ui.frame.at(x, y).ch == L'┄');

  gpu.watts = 72;
  ui.sampleMs(60500);
  ui.screen();
  REQUIRE(ui.dots(186) == 2);
  REQUIRE(ui.dots(217) == 4);
  gpu.watts = 36;
  for (int i = 122; i <= 242; ++i) ui.sampleMs(i * 500);
  ui.screen();
  REQUIRE(ui.dots(186) == 2);

  gpu.powerLimitWatts = 180;
  ui.cfg.fahrenheit = true;
  ui.sampleMs(121500);
  const auto text = ui.screen();
  REQUIRE(text.find(L"Scale 0–180 W") != std::wstring::npos);
  REQUIRE(ui.dots(217) == 3);
  REQUIRE(text.find(L"Scale 32–212 F") != std::wstring::npos);
  REQUIRE(ui.dots(217, 8) == 9);
}

TEST_CASE("A larger timeline scale survives zoom and history wrap") {
  Monitor ui;
  ui.size = {100, 10};
  ui.cfg.showCpu = ui.cfg.showCpuHot = false;
  ui.cfg.showDiskRead = true;
  ui.openSaved();
  ui.state.latest.diskRead = Sample{120, "MiB/s", ""};
  ui.sample(0);
  REQUIRE(ui.screen().find(L"Scale 0–200 MiB/s") != std::wstring::npos);
  ui.state.latest.diskRead = Sample{25, "MiB/s", ""};
  for (int i = 1; i <= 62; ++i) ui.sampleMs(i * 500);
  ui.key(Command::ZoomIn);
  ui.screen();
  REQUIRE(ui.dots(99) == 2);
  for (int i = 63; i <= 700; ++i) ui.sampleMs(i * 500);
  ui.key(Command::ZoomOut);
  ui.screen();
  REQUIRE(ui.dots(99) == 2);
}

TEST_CASE("Fixed time columns retain their width and aggregation while scrolling") {
  for (int width : {80, 168, 180, 182}) {
    Monitor ui;
    ui.size = {width + 36, 10};
    ui.cfg.showCpuHot = false;
    ui.openSaved();
    auto poll = [&](int i, double value) {
      ui.state.latest.cpu = Sample{value, "%", ""};
      ui.sampleMs(i * 500);
    };
    for (int i = 0; i < 120; ++i) poll(i, 0);
    // Both readings land in one column at 80 cells. At larger widths
    // they occupy adjacent, sometimes multi-cell, spans.
    poll(120, 72);
    poll(121, 9);
    std::vector<int> expected;
    for (int i = 122; i <= 238; ++i) {
      poll(i, 0);
      for (auto mode : {TimelineAgg::Max, TimelineAgg::Avg}) {
        ui.cfg.timelineAgg = mode;
        ui.screen();
        std::vector<int> heights;
        for (int x = 36; x < ui.size.width; ++x) {
          REQUIRE(ui.frame.at(x, 6).ch != L' ');
          if (const auto n = ui.dots(x)) heights.push_back(n);
        }
        if (width == 80) {
          REQUIRE(heights.size() == 1);
          REQUIRE(heights.front() == (mode == TimelineAgg::Max ? 12 : 6));
        } else {
          if (i == 122 && mode == TimelineAgg::Max) expected = heights;
          REQUIRE(heights.size() >= 2);
          REQUIRE(heights.front() == 12);
          REQUIRE(heights.back() == 1);
          REQUIRE(heights == expected);
        }
      }
    }
  }
}

TEST_CASE("The first visible interval can start just outside the timeline") {
  Monitor ui;
  ui.size = {218, 10};
  ui.cfg.showCpuHot = false;
  ui.openSaved();
  ui.state.latest.cpu = Sample{0, "%", ""};
  for (int i = 0; i <= 120; ++i) ui.sampleMs(i * 501);
  ui.screen();
  for (int x = 36; x < ui.size.width; ++x) REQUIRE(ui.frame.at(x, 6).ch == L'·');
}

TEST_CASE("Slow and missing timeline polls leave gaps even after changing refresh speed") {
  Monitor ui;
  ui.size = {277, 10};
  ui.cfg.showCpuHot = false;
  ui.openSaved();
  ui.key(Command::ZoomIn);
  ui.state.latest.cpu = Sample{0, "%", ""};
  ui.sample(0);
  ui.sampleMs(520);  // Small scheduling delay.
  ui.state.latest.cpu.reset();
  ui.sample(1);
  ui.state.latest.cpu = Sample{0, "%", ""};
  ui.sampleMs(1500);
  ui.sample(3);  // Two skipped polls.
  ui.cfg.refreshMs = 2000;
  ui.screen();
  for (int x = 216; x <= 240; ++x) {
    const bool missing = (x > 220 && x <= 224) || (x > 228 && x <= 236);
    REQUIRE(ui.frame.at(36 + x, 6).ch == (missing ? L' ' : L'·'));
  }
}

TEST_CASE("Workload presets use per-server and per-device histories without editing saved options") {
  Monitor ui;
  ui.devices(1);
  ui.cfg.showGpuTemp = false;
  ui.cfg.fahrenheit = true;
  auto& gpu = ui.state.latest.gpus[0];
  gpu.hotspotC = 50;
  gpu.throttled = true;
  gpu.memActivityPct = 5;
  auto& server = ui.state.latest.inference.emplace_back();
  server.engine = "vLLM";
  server.id = "one";
  server.generation = 50;
  server.prompt = 300;
  server.queued = 3;
  ui.sample(0);
  ui.openSaved();
  const auto saved = ui.screen();
  ui.key(Command::CyclePreset);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"Prompt", L"300.0 tok/s"));
  REQUIRE(sameRow(text, L"Queued", L"3"));
  REQUIRE(sameRow(text, L"MemCtrl", L"5.0 %"));
  ui.key(Command::CyclePreset);
  text = ui.screen();
  REQUIRE(text.find(L"Disk Read") != std::wstring::npos);
  REQUIRE(text.find(L"│ RAM ") != std::wstring::npos);
  REQUIRE(text.find(L"│ Prompt ") == std::wstring::npos);
  ui.key(Command::CyclePreset);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Temp", L"104.0 F"));
  REQUIRE(text.find(L"Avg 104.0") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Hotspot", L"122.0 F"));
  REQUIRE(sameRow(text, L"Throttled", L"Yes"));
  ui.key(Command::CyclePreset);
  REQUIRE(ui.state.preset == TimelinePreset::Activity);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen() == saved);
  REQUIRE(!ui.cfg.showGpuTemp);
}

TEST_CASE("Large systems can reach every chart and switch core density in a short terminal") {
  Monitor ui;
  ui.devices(10);
  ui.size = {48, 12};
  for (unsigned i = 0; i < 64; ++i) ui.state.latest.cpuCores.push_back({0, i, double(i)});
  ui.openSaved();
  REQUIRE(ui.screen().find(L"Device 1/12") != std::wstring::npos);
  for (int i = 0; i < 10; ++i) {
    ui.key(Command::CpuBarsPageDown);
    const auto page = ui.screen();
    REQUIRE(page.find(L"▾ GPU " + std::to_wstring(i)) != std::wstring::npos);
    ui.key(Command::CpuBarsPageDown);
    REQUIRE(ui.screen().find(L"Temp") != std::wstring::npos);
  }
  ui.key(Command::ViewCustom);
  for (int i = 0; i < 10; ++i) ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"▾ GPU 9") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  REQUIRE(ui.screen().find(L"▾ CPU") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"RAM") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"PgUp/PgDn") != std::wstring::npos);
  ui.key(Command::CycleCpuMeters);
  REQUIRE(ui.screen().find(L"63 [") != std::wstring::npos);
  ui.key(Command::CycleCpuMeters);
  REQUIRE(ui.screen().find(L"63 [") == std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ CPU") != std::wstring::npos);
  for (const auto size : {Viewport{1, 1}, Viewport{9, 5}, Viewport{24, 8}}) {
    ui.size = size;
    for (const auto cmd : {Command::ViewTimelines, Command::ViewCustom, Command::ViewOverview}) {
      ui.key(cmd);
      ui.screen();
      REQUIRE(ui.frame.width == size.width);
      REQUIRE(ui.frame.height == size.height);
    }
  }
}

TEST_CASE("The inspection cursor disambiguates a zero and a spike sharing one column") {
  Monitor ui;
  ui.size = {97, 11};
  ui.cfg.showCpuHot = false;
  ui.openSaved();
  ui.key(Command::ZoomOut);
  ui.state.latest.cpu = Sample{100, "%", ""};
  ui.sample(0);
  ui.state.latest.cpu = Sample{0, "%", ""};
  ui.sample(1);
  ui.screen();
  REQUIRE(ui.frame.at(96, 3).ch != L' ');
  ui.cfg.timelineAgg = TimelineAgg::Avg;
  ui.screen();
  REQUIRE(ui.frame.at(96, 3).ch == L' ');
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"0.0 %"));
  REQUIRE(ui.screen().find(L"Avg 50.0") != std::wstring::npos);
  REQUIRE(ui.frame.at(96, 7).ch == L'·');
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"100.0 %"));
  REQUIRE(ui.frame.at(96, 7).ch != L'·');
}

TEST_CASE("Empty presets explain missing sources and short server labels keep their identity") {
  Monitor ui;
  ui.openSaved();
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"No server detected") != std::wstring::npos);
  ui.key(Command::CyclePreset);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"No GPUs detected") != std::wstring::npos);
  ui.key(Command::CyclePreset);
  ui.key(Command::CyclePreset);
  ui.size = {42, 16};
  for (int pid : {2001, 2002}) {
    auto& server = ui.state.latest.inference.emplace_back();
    server.pid = pid;
    server.engine = "llama.cpp";
    server.id = std::to_string(pid);
    server.generation = pid - 2000;
  }
  ui.sample(0);
  const auto text = ui.screen();
  REQUIRE(text.find(L"#2001") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Gen", L"1.0 tok/s"));
  REQUIRE(text.find(L"#2002") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Gen", L"2.0 tok/s"));
}
