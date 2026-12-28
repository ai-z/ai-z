#include "monitor_fixture.h"

TEST_CASE("Intel client activity has its own chart and preserves per-GPU device readings") {
  Monitor ui;
  ui.devices(2);
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct.reset();
  gpu.clientBusyPct = 32;
  ui.state.latest.gpus[1].clientBusyPct = 5;
  ui.sample(1);
  ui.key(Command::ViewOverview);
  auto overview = ui.screen();
  REQUIRE(sameRow(overview, L"GPU 0 clients", L"32.0%"));
  REQUIRE(sameRow(overview, L"GPU 1:", L"80.0%"));

  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"Clients", L"32%"));
  gpu.clientBusyPct.reset();
  ui.sample(2);
  REQUIRE(sameRow(ui.screen(), L"Clients", L"N/A"));
  gpu.clientBusyPct = 50;
  gpu.utilPct = 0;
  ui.sample(3);
  ui.key(Command::ViewOverview);
  overview = ui.screen();
  REQUIRE(sameRow(overview, L"GPU 0:", L"0.0%"));
  REQUIRE(overview.find(L"GPU 0 clients") == std::wstring::npos);
}

TEST_CASE("GPU focus follows the user across dashboards and the process filter") {
  Monitor ui;
  ui.devices(2);
  ui.sample(1);
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Total PCIe RX", L"105.0 MiB/s"));
  ui.key(Command::ViewOverview);
  ui.key(Command::CycleGpu);
  ui.key(Command::CycleGpu);
  auto text = ui.screen();
  REQUIRE(text.find(L"[Tab] GPU 1") != std::wstring::npos);
  REQUIRE(text.find(L"> GPU 1") != std::wstring::npos);
  REQUIRE(text.find(L"4.0/16.0 GiB") != std::wstring::npos);
  REQUIRE(text.find(L"12.0 free") != std::wstring::npos);

  ui.key(Command::ViewTimelines);
  text = ui.screen();
  REQUIRE(text.find(L"▾ GPU 1") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Usage", L"80.0 %"));
  REQUIRE(sameRow(text, L"Power", L"130.0 W"));
  REQUIRE(sameRow(text, L"Temp", L"60.0 C"));
  REQUIRE(sameRow(text, L"VRAM", L"25.0 %"));
  REQUIRE(sameRow(text, L"PCIe RX", L"100.0 MiB/s"));
  REQUIRE(text.find(L"GPU 0") == std::wstring::npos);
  REQUIRE(text.find(L"Total PCIe") == std::wstring::npos);

  ui.key(Command::ViewCustom);
  text = ui.screen();
  REQUIRE(text.find(L"GPU 0") == std::wstring::npos);
  REQUIRE(text.find(L"▾ GPU 1") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Clock", L"1234.0 MHz"));
  REQUIRE(text.find(L"1700.0 MHz") == std::wstring::npos);
  REQUIRE(sameRow(text, L"MemCtrl", L"N/A"));

  ui.key(Command::NavProcesses);
  updateProcesses(ui.state, {{1, "a", "", 1, 0, 1, 0, {}, 0}, {2, "b", "", 2, 0, 2, 0, {}, 1}});
  const auto& processes = ui.state.processes;
  REQUIRE(processes.visible.size() == 1);
  REQUIRE(processes.rows[processes.visible.front()].pid == 2);
  ui.key(Command::CycleGpu);
  REQUIRE(processes.visible.size() == 2);
  REQUIRE(!ui.state.selectedGpu());
  ui.key(Command::CycleGpu);
  ui.key(Command::Back);
  ui.key(Command::ViewOverview);
  REQUIRE(ui.screen().find(L"> GPU 0") != std::wstring::npos);
  ui.key(Command::NavProcesses);
  ui.key(processKey('G'));
  REQUIRE(!ui.state.selectedGpu());
}

TEST_CASE("Absent and single GPUs have no selector and never borrow a PCIe reading") {
  Monitor ui;
  for (const int count : {0, 1}) {
    ui.devices(count);
    if (count) ui.state.latest.gpus[0].pcieRxMBps.reset();
    ui.sample(count);
    for (const auto cmd : {Command::ViewOverview, Command::ViewTimelines, Command::ViewDmon, Command::ViewCustom}) {
      ui.key(cmd);
      ui.key(Command::CycleGpu);
      REQUIRE(!ui.state.selectedGpu());
      const auto text = ui.screen();
      REQUIRE(text.find(L"[Tab]") == std::wstring::npos);
      REQUIRE(text.find(L"105.0 MiB/s") == std::wstring::npos);
      if (!count) REQUIRE(text.find(L"GPU 0") == std::wstring::npos);
    }
  }
}

TEST_CASE("System-wide PCIe counters stay labeled and do not follow a selected adapter") {
  Monitor ui;
  ui.devices(2);
  for (auto& gpu : ui.state.latest.gpus) gpu.pcieRxMBps.reset();
  ui.state.latest.pcieRx = Sample{72, "MiB/s", "pdh"};
  ui.sample(1);
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"System PCIe RX", L"72.0 MiB/s"));
  ui.key(Command::CycleGpu);
  REQUIRE(sameRow(ui.screen(), L"PCIe RX", L"N/A"));
  REQUIRE(ui.screen().find(L"72.0 MiB/s") == std::wstring::npos);
}

TEST_CASE("Activity fits four GPUs at 80x24 and pages before shrinking either history below two rows") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(4);
  ui.cfg.showGpuClock = ui.cfg.showGpuMemClock = true;
  for (int i = 0; i < 4; ++i) {
    auto& gpu = ui.state.latest.gpus[i];
    gpu.utilPct = 100.0 - 12.5 * i;
    gpu.smActivePct = 12.5 * (i + 1);
  }
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(ui.state.preset == TimelinePreset::Activity);
  REQUIRE(text.find(L"MHz") == std::wstring::npos);
  REQUIRE(text.find(L"VRAM") != std::wstring::npos);
  REQUIRE(text.find(L"Power") != std::wstring::npos);
  REQUIRE(ui.frame.at(30, 1).ch == L'-');
  for (int i = 0; i < 4; ++i) {
    REQUIRE(text.find(L"▾ GPU " + std::to_wstring(i)) != std::wstring::npos);
    const int top = 3 + 5 * i;
    if (i) REQUIRE(ui.frame.at(79, top - 1).ch == L'─');
    REQUIRE(ui.frame.at(28, top).ch == L'├');
    REQUIRE(ui.frame.at(28, top + 2).ch == L'├');
    for (int x = 30; x < 80; ++x) REQUIRE(ui.frame.at(x, top + 1).underline);
    REQUIRE(ui.dots(79, top, 2) == 8 - i);
    REQUIRE(ui.dots(79, top + 2, 2) == i + 1);
  }
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"▾ CPU") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ I/O") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ GPU") == std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  ui.key(Command::CpuBarsPageUp);
  ui.size.height = 23;
  REQUIRE(ui.screen().find(L"GPU 3") == std::wstring::npos);
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"GPU 3") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  REQUIRE(ui.screen().find(L"GPU 0") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ GPU 2") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ GPU 3") != std::wstring::npos);
  ui.key(Command::Activate);
  ui.key(Command::CycleGpu);
  ui.size = {100, 40};
  ui.key(Command::CyclePreset);
  REQUIRE(ui.state.preset == TimelinePreset::Saved);
  REQUIRE(sameRow(ui.screen(), L"Clock", L"1700.0 MHz"));
}

TEST_CASE("Activity reserves half the timeline area for GPUs and a quarter each for CPU and I/O") {
  Monitor ui;
  ui.devices(2);
  ui.state.latest.gpus[0].smActivePct = 25;
  ui.state.latest.gpus[1].smActivePct = 50;
  auto& server = ui.state.latest.inference.emplace_back();
  server.engine = "llama.cpp";
  server.id = "model";
  server.generation = 20;
  ui.sample(0);
  ui.size = {80, 24};
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.screen().find(L"▾ GPU 1") != std::wstring::npos);
  REQUIRE(ui.frame.at(1, 7).ch == L'▾');
  REQUIRE(ui.frame.at(3, 12).ch == L'C');
  REQUIRE(ui.frame.at(3, 17).ch == L'I');
  ui.key(Command::CycleGpu);
  for (const auto size : {Viewport{80, 24}, Viewport{100, 32}, Viewport{120, 40}, Viewport{160, 56}}) {
    ui.size = size;
    const auto text = ui.screen();
    const int quarter = (size.height - 4) / 4;
    REQUIRE(text.find(L"▾ GPU 1") == text.npos);
    REQUIRE(text.find(L"▾ CPU") != text.npos);
    REQUIRE(text.find(L"▾ I/O") != text.npos);
    REQUIRE(ui.frame.at(3, 2 + 2 * quarter).ch == L'C');
    REQUIRE(ui.frame.at(3, 2 + 3 * quarter).ch == L'I');
    REQUIRE(text.find(L"Disk Write") != text.npos);
    REQUIRE(text.find(L"Net TX") == text.npos);
    REQUIRE(text.find(L"Generation") == text.npos);
    REQUIRE(text.find(L"PgDn") != text.npos);
  }
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"20.0 tok/s"));
  REQUIRE(ui.screen().find(L"PgUp") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ I/O") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"Disk Read") == std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▾ I/O") != std::wstring::npos);
}

TEST_CASE("Compact I/O timelines share scales and follow the frozen CPU and GPU poll") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& live = ui.state.latest;
  live.diskRead = Sample{50, "MiB/s", ""};
  live.diskWrite = Sample{25, "MiB/s", ""};
  live.netRx = Sample{2.5 / 1024, "MiB/s", ""};
  live.netTx = Sample{1.25 / 1024, "MiB/s", ""};
  live.cpu = Sample{10, "%", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"Disk Read", L"50.0 MiB/s"));
  REQUIRE(sameRow(text, L"Disk Write", L"25.0 MiB/s"));
  REQUIRE(text.find(L"Net RX") == text.npos);
  REQUIRE(text.find(L"Net TX") == text.npos);
  REQUIRE(ui.frame.at(29, 18).ch == L'╴');
  REQUIRE(ui.frame.at(29, 20).ch == L'╴');
  REQUIRE(ui.dots(79, 18, 2) == 4);
  REQUIRE(ui.dots(79, 20, 2) == 2);
  REQUIRE(ui.frame.at(79, 19).underline);
  live.diskRead = Sample{0, "MiB/s", ""};
  live.diskWrite.reset();
  live.cpu = Sample{20, "%", ""};
  ui.sample(2);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Disk Write", L"N/A"));
  REQUIRE(ui.frame.at(79, 19).ch == L'·');
  REQUIRE(ui.frame.at(79, 21).ch == L' ');
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  ui.key(Command::ZoomIn);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"10.0 %"));
  REQUIRE(sameRow(text, L"Disk Write", L"25.0 MiB/s"));
  REQUIRE(ui.dots(76, 20, 2) == 2);
  REQUIRE(ui.frame.at(76, 21).style == static_cast<std::uint16_t>(Style::FooterActive));
  ui.size = {120, 40};
  ui.screen();
  REQUIRE(ui.dots(114, 30, 4) == 8);
  REQUIRE(ui.dots(114, 34, 4) == 4);
}

TEST_CASE("Network histories are opt-in and H. Bars keeps both live network rates") {
  Monitor ui;
  ui.cfg.showNetRx = ui.cfg.showNetTx = true;
  ui.state.latest.netRx = Sample{15, "MiB/s", ""};
  ui.state.latest.netTx = Sample{10, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto activity = ui.screen();
  REQUIRE(activity.find(L"Net RX") == activity.npos);
  REQUIRE(activity.find(L"Net TX") == activity.npos);
  ui.key(Command::ViewCustom);
  REQUIRE(sameRow(ui.screen(), L"Net RX", L"15.0 MiB/s"));
  REQUIRE(sameRow(ui.screen(), L"Net TX", L"10.0 MiB/s"));
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Net RX", L"15.0 MiB/s"));
  REQUIRE(sameRow(ui.screen(), L"Net TX", L"10.0 MiB/s"));
}

TEST_CASE("Short terminals fit both disk histories and expand them on resize") {
  Monitor ui;
  ui.size = {80, 8};
  ui.state.latest.diskRead = Sample{50, "MiB/s", ""};
  ui.state.latest.diskWrite = Sample{25, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  ui.key(Command::Down);
  auto text = ui.screen();
  REQUIRE(text.find(L"▾ I/O") != text.npos);
  REQUIRE(text.find(L"Disk Read") != text.npos);
  REQUIRE(text.find(L"Disk Write") != text.npos);
  REQUIRE(ui.frame.at(79, 3).ch == L'▄');
  REQUIRE(ui.frame.at(79, 4).ch == L'┄');
  REQUIRE(ui.frame.at(79, 5).ch == L'▂');
  ui.size = {80, 24};
  text = ui.screen();
  REQUIRE(text.find(L"Disk Read") != text.npos);
  REQUIRE(text.find(L"Disk Write") != text.npos);
  REQUIRE(ui.frame.at(3, 12).ch == L'I');
}

TEST_CASE("H. Bars aligns four GPU boxes with Timelines and shows current percentages on a shared scale") {
  Monitor ui;
  ui.devices(4);
  ui.size = {80, 24};
  for (int i = 0; i < 4; ++i) {
    auto& gpu = ui.state.latest.gpus[i];
    gpu.utilPct = i * 30;
    gpu.smActivePct = 100 - 10 * i;
    gpu.pcieLinkGen = 4;
    gpu.pcieLinkWidth = 16;
    gpu.pcieTxMBps = i + 1;
  }
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  ui.screen();
  const auto timelines = ui.frame;
  ui.key(Command::ViewCustom);
  const auto text = ui.screen();
  REQUIRE(text.find(L"100%") != text.npos);
  REQUIRE(text.find(L"Now") == text.npos);
  REQUIRE(text.find(L"PCIe Gen4 x16") != text.npos);
  REQUIRE(sameRow(text, L"TX", L"4.0 MiB/s"));
  for (int i = 0; i < 4; ++i) {
    const int top = 3 + i * 5;
    REQUIRE(text.find(L"▾ GPU " + std::to_wstring(i)) != text.npos);
    REQUIRE(ui.frame.at(0, top - 1).ch == L'╭');
    REQUIRE(ui.frame.at(0, top + 3).ch == L'╰');
    for (int y = top; y < top + 3; ++y) {
      REQUIRE(ui.frame.at(28, y).ch == L'├');
      REQUIRE(ui.frame.at(29, y).ch == L'╴');
      for (int x = 0; x < 28; ++x) REQUIRE(ui.frame.at(x, y).ch == timelines.at(x, y).ch);
    }
    for (int x = 0; x < 50; ++x) {
      REQUIRE(ui.frame.at(30 + x, top).ch == (x < 15 * i ? L'▆' : L'·'));
      REQUIRE(ui.frame.at(30 + x, top + 2).ch == (x < 50 - 5 * i ? L'▆' : L'·'));
    }
  }
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"▾ CPU") != text.npos);
  REQUIRE(ui.screen().find(L"▾ I/O") != text.npos);
  ui.key(Command::CpuBarsPageUp);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ GPU 3") != text.npos);
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.screen().find(L"▸ GPU 3") != text.npos);
  ui.key(Command::Right);
  ui.key(Command::ViewCustom);
  REQUIRE(ui.screen().find(L"▾ GPU 3") != text.npos);
}

TEST_CASE("H. Bars fits GPU details, CPU with RAM, and I/O at 80x24") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& live = ui.state.latest;
  live.gpus[0].memActivityPct = 40;
  live.gpus[0].encoderUtilPct = 60;
  live.gpus[0].decoderUtilPct = 0;
  live.cpu = Sample{20, "%", ""};
  live.cpuMax = Sample{80, "%", ""};
  live.ramPct = Sample{65, "%", ""};
  for (unsigned i = 0; i < 16; ++i) live.cpuCores.push_back({0, i, double(i)});
  live.diskRead = Sample{80, "MiB/s", ""};
  live.diskWrite = Sample{40, "MiB/s", ""};
  live.netRx = Sample{4.0 / 1024, "MiB/s", ""};
  live.netTx = Sample{2.0 / 1024, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewCustom);
  const auto text = ui.screen();
  REQUIRE(sameRow(text, L"MCtrl", L"40%"));
  REQUIRE(sameRow(text, L"Enc", L"60%"));
  REQUIRE(sameRow(text, L"Dec", L"0%"));
  REQUIRE(text.find(L"▾ Memory") == text.npos);
  REQUIRE(text.find(L"▾ CPU") < text.find(L"│ RAM"));
  REQUIRE(text.find(L"│ RAM") < text.find(L"▾ I/O"));
  REQUIRE(sameRow(text, L"RAM", L"65.0 %"));
  REQUIRE(sameRow(text, L"Disk Read", L"80.0 MiB/s"));
  REQUIRE(sameRow(text, L"Disk Write", L"40.0 MiB/s"));
  REQUIRE(sameRow(text, L"Net RX", L"4.0 KiB/s"));
  REQUIRE(sameRow(text, L"Net TX", L"2.0 KiB/s"));
  REQUIRE(sameRow(text, L"Disk Write", L"100 MiB/s"));
  REQUIRE(sameRow(text, L"Net TX", L"5 KiB/s"));
  // Equal fractions of different scales fill the same number of cells.
  for (int x = 30; x < 67; ++x) {
    REQUIRE(ui.frame.at(x, 17).ch == (x < 60 ? L'▆' : L'·'));
    REQUIRE(ui.frame.at(x, 18).ch == (x < 45 ? L'▆' : L'·'));
    REQUIRE(ui.frame.at(x, 19).ch == ui.frame.at(x, 17).ch);
    REQUIRE(ui.frame.at(x, 20).ch == ui.frame.at(x, 18).ch);
  }
  REQUIRE(text.find(L"All cores (16)") != text.npos);
  REQUIRE(sameRow(text, L"PgUp/PgDn", L"1/3"));
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(sameRow(ui.screen(), L"PgUp/PgDn", L"2/3"));
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"15 [") != text.npos);
  ui.key(Command::Down);
  ui.key(Command::Activate);
  const auto folded = ui.screen();
  REQUIRE(folded.find(L"▸ CPU") != text.npos);
  REQUIRE(folded.find(L"│ RAM") == text.npos);
  REQUIRE(folded.find(L"Disk Read") != text.npos);
  ui.key(Command::Down);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ I/O") != text.npos);
  REQUIRE(ui.screen().find(L"Disk Read") == text.npos);
  REQUIRE(ui.screen().find(L"Net TX") == text.npos);
}

TEST_CASE("CPU boxes show RAM used and total in GB without changing the live percentage bar") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(1);
  auto& live = ui.state.latest;
  constexpr double gibPerGB = 1e9 / 1073741824.0;
  live.ram = RamUsage{86.1 * gibPerGB, 128 * gibPerGB, 100 * 86.1 / 128};
  live.ramPct = Sample{live.ram->usedPct, "%", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"│ RAM", L"86.1 GB/128 GB"));
  REQUIRE(ui.frame.at(2, 14).ch == L'H');
  REQUIRE(ui.frame.at(2, 15).ch == L'R');
  REQUIRE(ui.frame.at(28, 15).ch == L'│');
  REQUIRE(ui.frame.at(0, 16).ch == L'╰');
  for (int x = 1; x < 28; ++x) REQUIRE(ui.frame.at(x, 16).ch == L'─');
  REQUIRE(ui.frame.at(28, 16).ch == L'╯');
  REQUIRE(ui.frame.at(3, 17).ch == L'I');
  ui.key(Command::ViewCustom);
  text = ui.screen();
  REQUIRE(sameRow(text, L"│ RAM", L"86.1 GB/128 GB"));
  REQUIRE(sameRow(text, L"│ RAM", L"67.3%"));
  const int ramRow = static_cast<int>(text.find(L"│ RAM") / (ui.frame.width + 1));
  REQUIRE(ui.frame.at(54, ramRow).ch == L'▆');
  REQUIRE(ui.frame.at(55, ramRow).ch == L'·');
  ui.key(Command::ViewOverview);
  REQUIRE(sameRow(ui.screen(), L"RAM used / total", L"86.1 GB/128 GB"));
  ui.key(Command::ViewCustom);
  ui.size = {42, 24};
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"86.1/128 GB  67%"));
  ui.cfg.showRamBars = false;
  REQUIRE(ui.screen().find(L"86.1 GB/128 GB") == text.npos);
}

TEST_CASE("Timelines fit RAM inside short CPU boxes and keep summary statistics when taller") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 20};
  ui.state.latest.cpu = Sample{25, "%", ""};
  ui.state.latest.cpuMax = Sample{80, "%", ""};
  ui.state.latest.ram = RamUsage{8, 32, 25};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto compact = ui.screen();
  REQUIRE(sameRow(compact, L"Usage 25%", L"Hot 80%"));
  REQUIRE(sameRow(compact, L"│ RAM", L"8.6 GB/34.4 GB"));
  REQUIRE(compact.find(L"╰ RAM") == compact.npos);
  ui.size.height = 32;
  const auto tall = ui.screen();
  REQUIRE(tall.find(L"Hottest Core") < tall.find(L"│ RAM"));
  REQUIRE(tall.find(L"│ RAM") < tall.find(L"Avg 25.0"));
  REQUIRE(sameRow(tall, L"Avg 25.0", L"Peak 30s 25.0"));
}

TEST_CASE("RAM totals follow the timeline cursor through capacity changes and gaps") {
  Monitor ui;
  ui.size = {80, 24};
  auto& live = ui.state.latest;
  auto poll = [&](int sec, double used, double total) {
    live.ram = RamUsage{used, total, 100 * used / total};
    live.ramPct = Sample{live.ram->usedPct, "%", ""};
    ui.sample(sec);
  };
  poll(0, 0, 16);
  live.ram.reset();
  live.ramPct.reset();
  ui.sample(1);
  poll(2, 8, 32);
  ui.key(Command::ViewTimelines);
  ui.key(Command::Toggle);
  poll(3, 16, 64);
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"8.6 GB/34.4 GB"));
  ui.key(Command::Left);
  REQUIRE(ui.screen().find(L"RAM ") == std::wstring::npos);
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"0.0 GB/17.2 GB"));
  ui.key(Command::ViewCustom);
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"17.2 GB/68.7 GB"));
}

TEST_CASE("H. Bars keeps GPU activity rows stable through missing polls and supports combined video") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.memActivityPct = 0;
  gpu.videoActivityPct = 20;
  ui.sample(0);
  ui.key(Command::ViewCustom);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"MCtrl", L"0%"));
  REQUIRE(sameRow(text, L"Video", L"20%"));
  REQUIRE(text.find(L"Enc") == text.npos);
  REQUIRE(text.find(L"Dec") == text.npos);
  gpu.memActivityPct.reset();
  gpu.videoActivityPct.reset();
  ui.sample(1);
  text = ui.screen();
  REQUIRE(sameRow(text, L"MCtrl", L"N/A"));
  REQUIRE(sameRow(text, L"Video", L"N/A"));
  ui.cfg.showGpuMemBars = ui.cfg.showGpuEncBars = ui.cfg.showGpuDecBars = false;
  text = ui.screen();
  REQUIRE(text.find(L"MCtrl") == text.npos);
  REQUIRE(text.find(L"Video") == text.npos);
}

TEST_CASE("I/O directions respect H. Bars settings without changing Timelines") {
  Monitor ui;
  ui.cfg.showDiskWriteBars = ui.cfg.showNetRxBars = false;
  ui.cfg.showDiskRead = ui.cfg.showNetRx = ui.cfg.showRam = true;
  ui.state.latest.diskRead = Sample{0, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewCustom);
  for (int i = 0; i < 2; ++i) {
    if (i) ui.key(Command::CyclePreset);
    const auto text = ui.screen();
    REQUIRE(text.find(L"▾ I/O") != text.npos);
    REQUIRE(sameRow(text, L"Disk Read", L"0.0 MiB/s"));
    REQUIRE(sameRow(text, L"Net TX", L"N/A"));
    REQUIRE(text.find(L"Disk Write") == text.npos);
    REQUIRE(text.find(L"Net RX") == text.npos);
    REQUIRE(text.find(L"▾ Memory") == text.npos);
  }
  ui.cfg.showDiskReadBars = ui.cfg.showNetTxBars = false;
  REQUIRE(ui.screen().find(L"▾ I/O") == std::wstring::npos);
  ui.key(Command::ViewTimelines);
  const auto timelines = ui.screen();
  REQUIRE(timelines.find(L"▾ Memory") != timelines.npos);
  REQUIRE(timelines.find(L"▾ Disk") != timelines.npos);
  REQUIRE(timelines.find(L"▾ Network") != timelines.npos);
}

TEST_CASE("H. Bars keeps VRAM and unavailable SM separate and stays live during timeline inspection") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 9};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  ui.key(Command::Toggle);
  ui.state.latest.gpus[0].utilPct = 70;
  ui.sample(1);
  ui.key(Command::ViewCustom);
  const auto text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"70%"));
  REQUIRE(sameRow(text, L"VRAM", L"50%"));
  REQUIRE(sameRow(text, L"SM", L"N/A"));
  REQUIRE(text.find(L"SMAM") == text.npos);
  REQUIRE(ui.frame.at(54, 4).ch == L'▆');
  REQUIRE(ui.frame.at(55, 4).ch == L'·');
  REQUIRE(ui.frame.at(30, 5).ch == L' ');
  ui.key(Command::Left);
  REQUIRE(ui.screen().find(L"▸ GPU 0") != text.npos);
  ui.key(Command::Right);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"10%"));
  REQUIRE(ui.state.frozen);
}

TEST_CASE("Saved bars label their full scale and keep meter lengths aligned across units") {
  Monitor ui;
  ui.size = {88, 24};  // 36 columns for labels, 39 for bars and 13 for the scale.
  ui.devices(1);
  ui.cfg.showCpuBars = ui.cfg.showCpuHotBars = ui.cfg.showRamBars = false;
  ui.cfg.showDiskReadBars = ui.cfg.showDiskWriteBars = ui.cfg.showNetRxBars = ui.cfg.showNetTxBars = false;
  ui.cfg.showGpuMemBars = ui.cfg.showGpuMemClockBars = false;
  ui.cfg.showGpuEncBars = ui.cfg.showGpuDecBars = false;
  ui.cfg.showPcieRxBars = ui.cfg.showPcieTxBars = ui.cfg.showVramBars = false;
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct = 50;
  gpu.gpuClockMHz = 1500;
  ui.sample(0);
  ui.key(Command::ViewCustom);
  ui.key(Command::CyclePreset);
  auto text = ui.screen();
  REQUIRE(ui.state.preset == TimelinePreset::Saved);
  REQUIRE(text.find(L"Scale") != text.npos);
  REQUIRE(sameRow(text, L"Clock", L"3000 MHz"));
  REQUIRE(text.find(L"VRAM") == text.npos);
  for (int x = 36; x < 75; ++x) {
    REQUIRE(ui.frame.at(x, 3).ch == (x < 56 ? L'▆' : L'·'));
    REQUIRE(ui.frame.at(x, 5).ch == ui.frame.at(x, 3).ch);
  }
  gpu.utilPct = 0;
  gpu.gpuClockMHz.reset();
  ui.sample(1);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Clock", L"N/A"));
  REQUIRE(ui.frame.at(36, 3).ch == L'·');
  REQUIRE(ui.frame.at(36, 5).ch == L' ');
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.screen().find(L"T Saved") != text.npos);
}
