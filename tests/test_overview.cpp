#include "monitor_fixture.h"

TEST_CASE("Overview separates live GPU, CPU and disk histories from DMON and the busiest GPU processes") {
  Monitor ui;
  ui.devices(2);
  ui.state.gpuDeviceNames = {"Card A", "Card B"};
  ui.state.latest.cpu = Sample{12, "%", ""};
  ui.state.latest.diskRead = Sample{35, "MiB/s", ""};
  ui.state.latest.diskWrite = Sample{23, "MiB/s", ""};
  ui.state.latest.gpus[0].pcieTxMBps = 20;
  ui.state.latest.gpus[1].pcieTxMBps = 90;
  ui.state.customGpuProcesses = {
      {45, "idle", "", 0, 0, 0, 2, {}, 0},
      {22, "smaller", "", 0, 0, 50, 1, {}, 0},
      {11, "bigger", "", 0, 0, 50, 5, {}, 1},
      {33, "busy", "", 0, 0, 98, 2, {}, 1},
      {10, "host", "", 100, 0, {}, {}, {}, {}},
      {14, "unknown", "", 0, 0, {}, 9, {}, 0}};
  ui.state.processes.paused = true;
  ui.state.processes.query = "ignored";
  ui.sample(0);
  const auto overview = activeCustomView(ui.state, ui.cfg);
  REQUIRE(overview);
  REQUIRE(overview->gpuProcesses);
  REQUIRE(overview->cpuProcessRows == 0);
  REQUIRE(overview->ramProcessRows == 0);
  for (const Viewport size : {Viewport{80, 24}, Viewport{142, 52}}) {
    ui.size = size;
    const auto text = ui.screen();
    const int stride = size.width + 1;
    for (const auto name : {L"GPU 0:", L"GPU 1:", L"CPU history:", L"Disk read:", L"Disk write:"}) {
      REQUIRE(text.find(name) != text.npos);
      REQUIRE(static_cast<int>(text.find(name) % stride) < size.width / 2);
    }
    REQUIRE(text.find(L"DMON") / stride == static_cast<std::size_t>(size.height - 1));
    REQUIRE(sameRow(text, L"GPU 0:", L"gpu util"));
    for (const auto name : {L"util", L"vram", L"rxpci", L"txpci", L"Top GPU processes"}) {
      REQUIRE(text.find(name) != text.npos);
      REQUIRE(static_cast<int>(text.find(name) % stride) > size.width / 2);
    }
    REQUIRE(text.find(L"ecc_cor") == text.npos);
    REQUIRE(text.find(L"pcie_mode") == text.npos);
    REQUIRE(text.find(L"Top GPU processes") / stride == static_cast<std::size_t>(size.height - 8));
    REQUIRE(text.find(L"busy") < text.find(L"bigger"));
    REQUIRE(text.find(L"bigger") < text.find(L"smaller"));
    REQUIRE(text.find(L"smaller") < text.find(L"idle"));
    REQUIRE(text.find(L"idle") != text.npos);
    REQUIRE(text.find(L"unknown") == text.npos);
    REQUIRE(text.find(L"host") == text.npos);
    REQUIRE(maxCustomScroll(ui.state, ui.cfg, ui.size) == 0);
  }

  ui.size = {80, 24};
  for (int n = 1; n < 20; ++n) ui.sampleMs(n * 500);
  const auto live = ui.screen();
  REQUIRE(live.find(L"Top GPU processes") / 81 == 16);
  REQUIRE(live.find(L"100.0    90.0") / 81 == 3);
  REQUIRE(live.find(L"Columns 1–4/7 →") / 81 == 22);
  for (int i = 0; i < 7; ++i) ui.key(Command::Right);
  REQUIRE(ui.screen().find(L"pclk") != live.npos);
  REQUIRE(ui.screen().find(L"← Columns") / 81 == 22);
  ui.key(Command::CycleGpu);
  ui.size = {142, 24};
  const auto focused = ui.screen();
  REQUIRE(focused.find(L"DMON") / 143 == 23);
  REQUIRE(focused.find(L"Columns") == focused.npos);
  REQUIRE(focused.find(L"Card A") != focused.npos);
  REQUIRE(focused.find(L"Card A") == focused.rfind(L"Card A"));
  REQUIRE(sameRow(focused, L"> GPU 0:", L"gpu util"));
  REQUIRE(focused.find(L"> GPU 0:") != live.npos);
  REQUIRE(focused.find(L"GPU 1:") == live.npos);
  REQUIRE(focused.find(L"rxpci") != live.npos);
  REQUIRE(focused.find(L"100.0    90.0") == live.npos);
  REQUIRE(focused.find(L"busy") == live.npos);
  REQUIRE(focused.find(L"unknown") != live.npos);
  REQUIRE(focused.find(L"smaller") != live.npos);
  ui.size = {54, 16};
  ui.key(Command::CustomPageDown);
  REQUIRE(ui.screen().find(L"Top GPU processes") != live.npos);
  REQUIRE(ui.cfg.viewOptions.empty());
}

TEST_CASE("Overview keeps PCIe traffic visible on devices with combined counters") {
  Monitor ui;
  ui.devices(2);
  ui.size = {142, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieRxMBps.reset();
  gpu.pcieCombinedGBps = 1.25;
  ui.state.latest.gpus[1].pcieTxMBps = 0;
  ui.sample(1);
  const auto all = ui.screen();
  REQUIRE(sameRow(all, L"rxpci", L"txpci"));
  REQUIRE(sameRow(all, L"txpci", L"pcie"));
  REQUIRE(all.find(L"1.250") != all.npos);
  ui.key(Command::CycleGpu);
  const auto combined = ui.screen();
  REQUIRE(combined.find(L"rxpci") == combined.npos);
  REQUIRE(combined.find(L"1.250") != combined.npos);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"rxpci") != combined.npos);
  REQUIRE(ui.screen().find(L"1.250") == combined.npos);
}

TEST_CASE("Overview fits three processes in short terminals and leaves custom widget sizes alone") {
  Monitor ui;
  ui.devices(1);
  ui.size = {96, 20};
  for (int i = 1; i <= 6; ++i) {
    ui.state.customGpuProcesses.push_back({i, "gpu-" + std::to_string(i), "", 0, 0, {}, double(8 - i), {}, 0});
    ui.state.customCpuProcesses.push_back({i, "job-" + std::to_string(i), {}, 1, 1024});
  }
  const auto text = ui.screen();
  REQUIRE(text.find(L"gpu-3") != text.npos);
  REQUIRE(text.find(L"gpu-4") == text.npos);
  REQUIRE(text.find(L"job-1") == text.npos);
  REQUIRE(text.find(L"gpu-1") < text.find(L"gpu-2"));
  ui.state.customGpuProcesses.clear();
  REQUIRE(ui.screen().find(L"No GPU processes reported") != text.npos);

  ui.state.customGpuProcesses.push_back({7, "gpu-worker", "", 0, 0, 87, 2, {}, 0});
  std::string error;
  ui.state.overrideView = parseCustomView(R"({"version":1,"title":"Small","layout":{
    "type":"column","children":[{"type":"timeline","metric":"cpu.usage","label":"CPU","height":2},
    {"type":"processTable","label":"Processes","rows":2},
    {"type":"processTable","label":"GPU jobs","sortBy":"gpu","rows":1}]}})", error);
  REQUIRE(ui.state.overrideView);
  REQUIRE(ui.state.overrideView->gpuProcesses);
  REQUIRE(ui.state.overrideView->cpuProcessRows == 2);
  ui.key(Command::ViewCustom);
  const auto custom = ui.screen();
  REQUIRE(custom.find(L"Processes") / (ui.size.width + 1) == 4);
  REQUIRE(custom.find(L"job-2") != std::wstring::npos);
  REQUIRE(custom.find(L"job-3") == std::wstring::npos);
  REQUIRE(custom.find(L"GPU jobs") / (ui.size.width + 1) == 8);
  REQUIRE(custom.find(L"gpu-worker") != std::wstring::npos);
}

TEST_CASE("Wide Overview charts fill the plot without inventing data before the first sample") {
  Monitor ui;
  ui.devices(1);
  ui.size = {2 * 128 + 3, 32};  // Left pane is 128 columns, including the eight-cell axis.
  ui.cfg.timelineSamples = 12;
  auto& gpu = ui.state.latest.gpus.front();
  gpu.utilPct = 100;
  ui.sample(0);
  ui.screen();
  REQUIRE(ui.frame.at(8, 7).ch == L' ');
  REQUIRE(ui.frame.at(127, 7).ch != L' ');
  // Twelve half-second intervals over 120 columns, starting at t=0.
  ui.sampleMs(500);
  gpu.utilPct.reset();
  ui.sample(1);
  gpu.utilPct = 0;
  for (int i = 3; i <= 12; ++i) ui.sampleMs(i * 500);
  ui.screen();
  // The first two intervals are load and a gap.
  REQUIRE(ui.frame.at(8, 7).ch != L' ');
  REQUIRE(ui.frame.at(17, 7).ch != L' ');
  REQUIRE(ui.frame.at(18, 7).ch == L' ');
  REQUIRE(ui.frame.at(28, 7).ch == L'·');
}

TEST_CASE("Overview and Timelines agree on GPU bars as they scroll across wide and compressed plots") {
  for (const int width : {80, 174}) {
    Monitor ui;
    ui.devices(1);
    ui.openSaved();
    ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showPcieRx = false;
    ui.cfg.showVram = ui.cfg.showGpuPower = ui.cfg.showGpuTemp = false;
    const auto poll = [&](int i, double value) {
      ui.state.latest.gpus.front().utilPct = value;
      ui.sampleMs(i * 500);
    };
    for (int i = 0; i < 120; ++i) poll(i, 0);
    poll(120, 72);
    poll(121, 9);
    for (int i = 122; i <= 236; ++i) {
      poll(i, 0);
      if (i > 130 && i % 10) continue;
      for (auto mode : {TimelineAgg::Max, TimelineAgg::Avg}) {
        ui.cfg.timelineAgg = mode;
        // Both views have a six-row plot. Overview also has an eight-cell axis.
        ui.size = {2 * (width + 8) + 3, 32};
        ui.key(Command::ViewOverview);
        ui.screen();
        const auto overview = ui.frame;
        ui.size = {width + 36, 12};
        ui.key(Command::ViewTimelines);
        ui.screen();
        for (int x = 0; x < width; ++x) {
          for (int y = 0; y < 6; ++y)
            REQUIRE(overview.at(x + 8, y + 2).ch == ui.frame.at(x + 36, y + 3).ch);
        }
      }
    }
  }
}

TEST_CASE("A completed GPU column keeps its reading through the left edge of Overview") {
  Monitor ui;
  ui.devices(1);
  ui.size = {2 * 182 + 3, 32};  // 174 plot columns after the axis.
  auto& gpu = ui.state.latest.gpus.front();
  gpu.utilPct = 100;
  ui.sample(0);
  gpu.utilPct = 0;
  for (int i = 1; i <= 119; ++i) ui.sampleMs(i * 501);
  ui.screen();
  const auto before = ui.frame;
  ui.sampleMs(60120);
  ui.screen();
  // The clock advanced two columns. Even the partially visible oldest
  // column must keep its reading until the next whole-column scroll.
  for (int y = 2; y <= 7; ++y)
    for (int x = 8; x < 180; ++x)
      REQUIRE(ui.frame.at(x, y).ch == before.at(x + 2, y).ch);
  REQUIRE(ui.frame.at(8, 2).ch != L' ');

  // The 100% reading is slightly older than 60 seconds. It belongs to
  // the leftmost column but must not affect the numeric average.
  ui.cfg.showCpu = ui.cfg.showCpuHot = false;
  ui.cfg.showPcieRx = ui.cfg.showVram = ui.cfg.showGpuPower = ui.cfg.showGpuTemp = false;
  ui.size = {210, 12};
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Usage", L"0.0 %"));
  REQUIRE(sameRow(ui.screen(), L"Avg 0.0", L"Peak 30s 0.0"));

  ui.size = {2 * 182 + 3, 32};
  ui.key(Command::ViewOverview);
  ui.sampleMs(60621);
  ui.screen();
  REQUIRE(ui.frame.at(8, 7).ch == L'·');
}

TEST_CASE("Overview stays live at its configured duration when Timelines is frozen or zoomed") {
  Monitor ui;
  ui.devices(1);
  ui.size = {2 * 129 + 3, 32};  // 121 plot columns, one per half second.
  auto& gpu = ui.state.latest.gpus.front();
  gpu.utilPct = 100;
  ui.sample(0);
  ui.openSaved();
  ui.key(Command::Toggle);
  ui.key(Command::ZoomIn);
  gpu.utilPct = 0;
  ui.sample(1);  // A late poll leaves a half-second gap.
  for (int i = 3; i <= 120; ++i) ui.sampleMs(i * 500);
  for (auto view : {Command::ViewTimelines, Command::ViewCustom}) {
    ui.key(view);
    ui.key(Command::ViewOverview);
    ui.screen();
    REQUIRE(ui.frame.at(8, 2).ch != L' ');
    REQUIRE(ui.frame.at(9, 7).ch == L' ');
    REQUIRE(ui.frame.at(10, 7).ch == L'·');
    REQUIRE(ui.frame.at(128, 7).ch == L'·');
  }
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(text.find(L"PAUSED") != std::wstring::npos);
  REQUIRE(text.find(L"-30s") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Usage", L"100.0 %"));
}

TEST_CASE("Overview disk and inference scales survive a peak leaving the window") {
  Monitor ui;
  ui.size = {142, 52};
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "test";
  server.engine = "vLLM";
  server.source = "metrics";
  for (int i = 0; i <= 122; ++i) {
    const double value = i == 0 ? 120 : 25;
    server.generation = value;
    auto& host = ui.state.latest;
    host.diskRead = Sample{value, "MiB/s", ""};
    host.diskWrite = Sample{2., "MiB/s", ""};
    ui.sampleMs(i * 500);
    if (i != 1 && i != 122) continue;
    const auto text = ui.screen();
    std::size_t offset = 0;
    for (int chart = 0; chart < 3; ++chart) {
      offset = text.find(L"200.0 ┤", offset);
      REQUIRE(offset != std::wstring::npos);
      ++offset;
    }
  }
}
