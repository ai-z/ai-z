#include "monitor_fixture.h"

TEST_CASE("LLM fits a live Radiance server, its cache, latency and local GPU into 80x24") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(1);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "a";
  server.engine = "Radiance";
  server.model = "Qwen4-35B-A3B";
  server.source = "metrics";
  server.active = 1;
  server.queued = 0;
  server.generation = 182.3;
  server.prompt = 0;
  server.kvPct = 67;
  server.kvType = "i8";
  server.kvMaxTokens = 500008;
  server.kvMaxGiB = 5.23;
  server.modelLimit = 500000;
  server.prefixHitPct = 96.8;
  server.draftAcceptedPct = 50.1;
  server.requests = 644;
  server.meanFirstMs = 1510;
  server.meanTokenMs = 5.5;
  server.meanRequestMs = 11430;
  server.meanQueueMs = 0;
  ui.sample(1);
  server.generation = 174.6;
  ui.sample(2);
  ui.key(Command::ViewLlm);
  REQUIRE(ui.state.screen == Screen::Llm);
  const auto screen = ui.screen();
  REQUIRE(sameRow(screen, L"Qwen4-35B-A3B", L"Radiance"));
  REQUIRE(sameRow(screen, L"Active 1", L"Queued 0"));
  REQUIRE(sameRow(screen, L"Generation", L"174.6 tok/s"));
  REQUIRE(screen.find(L"Peak 182.3 tok/s") != screen.npos);
  REQUIRE(sameRow(screen, L"Prefill", L"0.0 tok/s"));
  REQUIRE(sameRow(screen, L"KV cache · i8", L"67.0%"));
  REQUIRE(sameRow(screen, L"KV capacity", L"500,008 tokens"));
  REQUIRE(sameRow(screen, L"Context limit", L"500,000"));
  REQUIRE(sameRow(screen, L"KV max / GPU", L"5.23 GiB"));
  REQUIRE(sameRow(screen, L"Prefix hits", L"96.8%"));
  REQUIRE(sameRow(screen, L"Draft accepted", L"50.1%"));
  REQUIRE(sameRow(screen, L"First token", L"1.51 s"));
  REQUIRE(sameRow(screen, L"Inter-token", L"5.50 ms"));
  REQUIRE(sameRow(screen, L"Queue wait", L"0.00 ms"));
  REQUIRE(sameRow(screen, L"Requests", L"644"));
  REQUIRE(sameRow(screen, L"Local GPU 0", L"160 W"));
  REQUIRE(sameRow(screen, L"VRAM", L"8.0 / 16.0 GiB"));
  REQUIRE(screen.find(L"6LLM") != screen.npos);
  ui.key(Command::Toggle);
  server.generation = 0;
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"174.6 tok/s"));
  REQUIRE(ui.screen().find(L"PAUSED") != screen.npos);
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"0.0 tok/s"));
  REQUIRE(!ui.state.frozen);
}

TEST_CASE("LLM scrolls completed time columns intact across throughput, cache and GPU charts") {
  // At 80 columns several polls share a cell. At 354 columns a single
  // poll can span multiple cells. Both must keep their original grouping.
  for (const int width : {80, 354}) {
    for (const auto mode : {TimelineAgg::Max, TimelineAgg::Avg}) {
      Monitor ui;
      ui.size = {width, 30};
      ui.cfg.timelineAgg = mode;
      ui.devices(1);
      ui.key(Command::ViewLlm);
      auto& server = ui.state.latest.inference.emplace_back();
      server.id = "server";
      server.requests = 1;
      auto& gpu = ui.state.latest.gpus.front();
      gpu.vramTotalGiB = 100;
      const auto poll = [&](int i, double value) {
        server.generation = server.prompt = server.kvPct = value;
        gpu.utilPct = gpu.vramUsedGiB = value;
        ui.sampleMs(i * 500);
      };
      for (int i = 0; i < 120; ++i) poll(i, 0);
      poll(120, 79);
      poll(121, 8);
      const int span = (width - 7) / 2;
      const auto bars = [&](int x, int y) {
        std::vector<int> heights;
        for (int i = 0; i < span; ++i)
          if (const int n = ui.dots(x + i, y, 4)) heights.push_back(n);
        return heights;
      };
      std::vector<int> expected;
      for (int i = 122; i <= 238; ++i) {
        poll(i, 0);
        if (i < 124 || (i > 137 && i % 7)) continue;
        ui.screen();
        if (expected.empty()) {
          expected = bars(2, 4);
          REQUIRE(!expected.empty());
          if (width == 80) {
            REQUIRE(expected.size() == 1);
            REQUIRE(expected.front() == (mode == TimelineAgg::Max ? 13 : 3));
          } else REQUIRE(expected.size() >= 2);
        }
        REQUIRE(bars(2, 4) == expected);
        REQUIRE(bars(2, 10) == expected);
        REQUIRE(bars(width - 2 - span, 5) == expected);
        REQUIRE(bars(2, 24) == expected);
        REQUIRE(bars(width - 2 - span, 24) == expected);
      }
    }
  }
}

TEST_CASE("Custom rate charts keep adjacent polls together as a completed column scrolls") {
  Monitor ui;
  ui.size = {80, 12};
  std::string error;
  ui.state.overrideView = parseCustomView(R"({"version":1,"title":"Rates","layout":{
    "type":"timeline","label":"Rate","metric":"llm.generation","height":4}})", error);
  REQUIRE(ui.state.overrideView);
  ui.key(Command::ViewCustom);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "server";
  server.generation = 79;
  ui.sampleMs(60000);
  server.generation = 8;
  ui.sampleMs(60500);
  server.generation = 0;
  for (int ms = 61000; ms <= 67000; ms += 500) {
    ui.sampleMs(ms);
    REQUIRE(ui.screen().find(L"Rate: 0.0 tok/s / 100.0 tok/s") != std::wstring::npos);
    int occupied = 0;
    for (int x = 0; x < ui.size.width; ++x)
      if (ui.dots(x, 2, 4)) ++occupied;
    REQUIRE(occupied == 1);
  }
  ui.sample(122);
  REQUIRE(ui.screen().find(L"Rate: 0.0 tok/s / 100.0 tok/s") != std::wstring::npos);
}

TEST_CASE("Long LLM history retains the whole oldest column until it leaves the screen") {
  Monitor ui;
  ui.size = {80, 30};
  ui.cfg.timelineSamples = 960;
  ui.cfg.timelineAgg = TimelineAgg::Max;
  ui.key(Command::ViewLlm);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "server";
  server.requests = 1;
  server.generation = 79;
  ui.sample(0);
  server.generation = 20;
  for (int i = 1; i <= 984; ++i) ui.sampleMs(500 * i);
  // At 492 s the first column still includes t=0, outside the exact 480 s peak window.
  REQUIRE(ui.screen().find(L"Peak 20.0 tok/s") != std::wstring::npos);
  REQUIRE(ui.dots(2, 4, 4) == 13);
  ui.sample(494);
  ui.screen();
  REQUIRE(ui.dots(2, 4, 4) == 3);
}

TEST_CASE("LLM keeps the throughput scale after a peak expires but updates the peak label") {
  Monitor ui;
  ui.size = {80, 30};
  ui.key(Command::ViewLlm);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "server";
  server.requests = 1;
  server.generation = 120;
  ui.sample(0);
  server.generation = 25;
  ui.sample(4);
  REQUIRE(ui.screen().find(L"Peak 120.0 tok/s") != std::wstring::npos);
  const auto before = ui.dots(37, 4, 4);
  REQUIRE(before > 0);
  ui.sample(63);
  REQUIRE(ui.screen().find(L"Peak 25.0 tok/s") != std::wstring::npos);
  REQUIRE(ui.dots(37, 4, 4) == before);
  // Elapsed time leaves a gap between samples after a long stall.
  REQUIRE(ui.frame.at(28, 7).ch == L' ');
}

TEST_CASE("LLM keeps servers separate, scrolls on small screens and edits only inference sources") {
  Monitor ui;
  ui.key(Command::ViewLlm);
  REQUIRE(ui.screen().find(L"No server detected") != std::wstring::npos);
  ui.key(Command::ConfigureView);
  REQUIRE(ui.state.screen == Screen::ViewSettings);
  REQUIRE(ui.screen().find(L"Monitoring") != std::wstring::npos);
  ui.key(Command::Toggle);
  REQUIRE(!ui.state.draft.inference.enabled);
  ui.key(Command::Back);
  REQUIRE(ui.cfg.inference.enabled);
  REQUIRE(ui.state.screen == Screen::Llm);
  ui.devices(2);
  InferenceTelemetry first, second;
  first.id = "a";
  first.engine = "llama.cpp";
  first.source = "slots";
  first.generation = 42;
  first.contextUsed = 170;
  first.contextSize = 4096;
  second.id = "b";
  second.engine = "vLLM";
  second.generation = 88;
  second.kvPct = 0;
  ui.state.latest.inference = {first, second};
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"Context", L"4.2%"));
  REQUIRE(sameRow(ui.screen(), L"tokens", L"170 / 4,096"));
  REQUIRE(ui.screen().find(L"KV cache") == std::wstring::npos);
  ui.key(Command::Right);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"88.0 tok/s"));
  REQUIRE(sameRow(ui.screen(), L"KV cache", L"0.0%"));
  REQUIRE(ui.screen().find(L"42.0 tok/s") == std::wstring::npos);
  ui.state.latest.inference = {second, first};
  ui.sample(2);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"88.0 tok/s"));
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"Local GPU 1") == std::wstring::npos);
  ui.size = {40, 13};
  REQUIRE(ui.screen().find(L"Generation") != std::wstring::npos);
  for (int i = 0; i < 4; ++i) ui.key(Command::CustomPageDown);
  REQUIRE(ui.screen().find(L"Local GPU 0") != std::wstring::npos);
  ui.key(Command::Left);
  REQUIRE(ui.state.llmScroll == 0);
  ui.key(Command::ViewDmon);
  REQUIRE(ui.state.screen == Screen::Dmon);
  ui.key(Command::ViewLlm);
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.state.screen == Screen::Timelines);
}

TEST_CASE("LLM distinguishes model listings, completed logs and disabled monitoring") {
  Monitor ui;
  ui.key(Command::ViewLlm);
  auto& s = ui.state.latest.inference.emplace_back();
  s.engine = "Ollama";
  s.source = "models";
  REQUIRE(ui.screen().find(L"loaded models only") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"tok/s") == std::wstring::npos);
  s.engine = "llama.cpp";
  s.source = "file";
  s.lastGeneration = 29.3;
  REQUIRE(sameRow(ui.screen(), L"Last generation", L"29.3 tok/s"));
  REQUIRE(ui.screen().find(L"Peak") == std::wstring::npos);
  ui.cfg.inference.enabled = false;
  REQUIRE(ui.screen().find(L"monitoring is off") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"29.3") == std::wstring::npos);
}
