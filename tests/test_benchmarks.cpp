#include "test_framework.h"
#include "../src/aiz/tui/ncurses_bench.h"
#include "../src/aiz/tui/tui_widgets.h"
#include "../src/aiz/bench/benchmark_runner.h"
#include "../src/aiz/winbridge/benchmark_json.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

using namespace aiz;

struct TestBench final : IBenchmark {
  std::string title;
  bool available = true;
  int calls = 0;
  std::string reason;
  bool failProbe = false, failReason = false;
  std::function<BenchResult()> perform = [] { return BenchResult{true, "12340 GFLOPS", 12340.0}; };

  std::string name() const override { return title; }
  bool isAvailable() const override {
    if (failProbe) throw std::runtime_error("probe failed");
    return available;
  }
  std::string unavailableReason() const override {
    if (failReason) throw std::runtime_error("provider failed");
    return reason;
  }
  BenchResult run() override {
    ++calls;
    return perform();
  }
};

TestBench& add(BenchDevice& device, BenchMetric metric, const std::string& backend, bool available = true,
               const std::string& version = {}, const std::string& reason = {}) {
  auto test = std::make_unique<TestBench>();
  auto& ref = *test;
  ref.title = backend + " test";
  ref.available = available;
  ref.reason = reason;
  device.tests.emplace_back(BenchSpec{metric, backend, std::move(test), version});
  return ref;
}

struct ScreenTest {
  TuiState state;
  Config config;
  BenchmarkView& view = state.benchmarks;
  std::jthread worker;

  explicit ScreenTest(bool startOnCategories = false) {
    applyCommand(state, config, Command::NavBenchmarks);
    view.devices.push_back({"GPU 0", "Example", {}});
    view.selected = {0, 0};
    if (!startOnCategories) key(Command::NextSection);
  }

  void key(Command command) { applyCommand(state, config, command); }

  std::wstring screen(int w = 80, int h = 24) {
    Frame frame;
    renderFrame(frame, {w, h}, state, config, false);
    std::wstring text;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) text += frame.at(x, y).ch;
      text += L'\n';
    }
    return text;
  }
};

TEST_CASE("Benchmark categories own their measurements and arrow keys follow pane focus") {
  ScreenTest ui(true);
  auto& basic = add(ui.view.devices.front(), BenchMetric::Fp32, "CUDA");
  auto& inference = ui.view.devices.emplace_back(BenchDevice{"CPU", "Example CPU", {}});
  inference.category = BenchCategory::Inference;
  auto& decode = add(inference, BenchMetric::DecodeProjection, "CPU");
  auto& memory = ui.view.devices.emplace_back(BenchDevice{"CPU", "Example CPU", {}});
  memory.category = BenchCategory::Memory;
  add(memory, BenchMetric::Copy1MiB, "CPU");
  REQUIRE(ui.view.categoryFocus);
  REQUIRE(ui.view.category == BenchCategory::Basic);
  REQUIRE(ui.screen().find(L"› Basic tests") != std::wstring::npos);
  ui.key(Command::Up);
  REQUIRE(ui.view.category == BenchCategory::Basic);
  ui.key(Command::Down);
  REQUIRE(ui.view.category == BenchCategory::Inference);
  REQUIRE(ui.screen().find(L"Decode (1 row)") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"Copy 1 MiB") == std::wstring::npos);
  REQUIRE(ui.screen(40, 10).find(L"› Inference shapes") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(!ui.view.categoryFocus);
  REQUIRE(ui.screen(40, 10).find(L"Decode 1") != std::wstring::npos);
  ncurses::benchRun(ui.worker, ui.view, true);
  ui.worker.join();
  REQUIRE(decode.calls == 1);
  REQUIRE(basic.calls == 0);
  REQUIRE(ui.view.total == 1);
  REQUIRE(ui.view.canExport());
  ui.key(Command::NextSection);
  ui.key(Command::Down);
  REQUIRE(ui.view.category == BenchCategory::Memory);
  REQUIRE(!ui.view.canExport());
  ui.key(Command::Up);
  REQUIRE(ui.view.canExport());
  REQUIRE(ui.view.selected.device == 1);
}

TEST_CASE("Advanced categories keep their full sweep in CLI and report output") {
  ScreenTest ui(true);
  auto& gpu = ui.view.devices.front();
  gpu.category = BenchCategory::Projections;
  auto& projection = add(gpu, BenchMetric::FfnUpQ4, "OpenCL");
  projection.perform = [] {
    return BenchResult{true, "100 GFLOPS (M=1 decode\nM=512 prefill)", 100, {}, false, "4096 x 11008"};
  };
  ui.key(Command::Down);
  ui.key(Command::Down);
  ui.key(Command::Down);
  REQUIRE(ui.view.category == BenchCategory::Projections);
  ncurses::benchRun(ui.worker, ui.view, true);
  ui.worker.join();
  REQUIRE(projection.calls == 1);
  REQUIRE(benchmarkResultsText(ui.view, 80).find(L"M=1 decode\n  M=512 prefill") != std::wstring::npos);
  const BenchMeasurement measurement{BenchMetric::FfnUpQ4, "OpenCL", "3.0", true, *gpu.tests.front().result};
  const auto html = bench::renderReport({{"FFN", false, measurement.displayText(), measurement}}, {}, 1);
  REQUIRE(html.find("data-category=\"projections\"") != std::string::npos);
  REQUIRE(html.find("M=512 prefill") != std::string::npos);
  for (auto category : {BenchCategory::Streaming, BenchCategory::Attention, BenchCategory::Blocks, BenchCategory::Blocks}) {
    ui.key(Command::Down);
    REQUIRE(ui.view.category == category);
    REQUIRE(!ui.view.canExport());
  }
}

TEST_CASE("Finishing benchmark discovery selects a test in the current category") {
  ScreenTest ui(true);
  ui.view.devices.clear();
  ui.view.selected = {};
  ui.view.detecting = true;
  ui.key(Command::Down);
  ui.key(Command::Right);
  REQUIRE(ui.view.category == BenchCategory::Inference);
  REQUIRE(ui.screen().find(L"Detecting") != std::wstring::npos);
  auto& basic = ui.view.devices.emplace_back(BenchDevice{"CPU", "Example", {}});
  add(basic, BenchMetric::Memory, "CPU");
  auto& inference = ui.view.devices.emplace_back(BenchDevice{"CPU", "Example", {}});
  inference.category = BenchCategory::Inference;
  add(inference, BenchMetric::DecodeProjection, "CPU");
  ui.view.detecting = false;
  ui.key(Command::None);
  REQUIRE(ui.view.selected.device == 1);
  REQUIRE(ui.view.selected.test == 0);
  REQUIRE(ui.screen().find(L"> Decode (1 row)") != std::wstring::npos);
}

TEST_CASE("Reports distinguish unavailable tests and recover from allocation errors") {
  BenchSpec spec{BenchMetric::Pcie, "CUDA", std::make_unique<TestBench>()};
  auto& test = static_cast<TestBench&>(*spec.benchmark);
  test.available = false;
  REQUIRE(bench::measure(spec).displayText() == "n/a");
  REQUIRE(test.calls == 0);
  test.available = true;
  test.perform = []() -> BenchResult { throw std::bad_alloc(); };
  REQUIRE(bench::measure(spec).displayText() == "FAIL: Insufficient memory for benchmark");
  test.perform = [] { return BenchResult{true, "42 GB/s"}; };
  REQUIRE(bench::measure(spec).displayText() == "42 GB/s");
  REQUIRE(test.calls == 2);
  test.perform = [] { return BenchResult{true, "invalid", 42.0, std::numeric_limits<double>::quiet_NaN()}; };
  REQUIRE(bench::measure(spec).displayText() == "FAIL: Invalid benchmark rate");
  test.perform = [] { return BenchResult{true, "invalid", -1.0}; };
  REQUIRE(!bench::run(test).ok);
}

TEST_CASE("Reports carry numeric PCIe rates and test conditions independently of the summary") {
  BenchSpec spec{BenchMetric::Pcie, "OpenCL", std::make_unique<TestBench>(), "3.0"};
  static_cast<TestBench&>(*spec.benchmark).perform = [] {
    return BenchResult{true, "finished", 14.25, 12.5, false, "128 MiB"};
  };
  const auto result = bench::measure(spec);
  REQUIRE(result.available);
  REQUIRE(result.metric == BenchMetric::Pcie);
  REQUIRE(result.backend == "OpenCL");
  REQUIRE(result.version == "3.0");
  REQUIRE(result.outcome.rate == 14.25);
  REQUIRE(result.outcome.txGBps == 12.5);
  REQUIRE(result.outcome.workload == "128 MiB");
  REQUIRE(result.displayText() == "finished");
}

TEST_CASE("The Intel matrix rows display floating-point and integer rates in trillions") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  for (const auto metric : {BenchMetric::GemmFp16, BenchMetric::GemmBf16, BenchMetric::GemmInt8}) {
    auto& test = add(gpu, metric, "oneAPI", true, "1.18");
    gpu.tests.back().result = test.run();
  }
  const auto screen = ui.screen();
  REQUIRE(screen.find(L"oneAPI 1.18") != std::wstring::npos);
  for (const auto* label : {L"FP16 GEMM", L"BF16 GEMM", L"INT8 GEMM"}) {
    const auto start = screen.find(label);
    REQUIRE(start != std::wstring::npos);
    const auto row = screen.substr(start, screen.find(L'\n', start) - start);
    REQUIRE(row.find(L"12.34") != std::wstring::npos);
    REQUIRE(row.find(label[0] == L'I' ? L"TOPS" : L"TFLOPS") != std::wstring::npos);
  }
  const auto compact = ui.screen(29, 20);
  REQUIRE(compact.find(L"FP16 \u00d7 TFLOPS") != std::wstring::npos);
  REQUIRE(compact.find(L"BF16 \u00d7 TFLOPS") != std::wstring::npos);
  REQUIRE(compact.find(L"INT8 \u00d7 TOPS") != std::wstring::npos);
}

TEST_CASE("ROCm remains identifiable when the compiler is unavailable") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  add(gpu, BenchMetric::Pcie, "ROCm");
  add(gpu, BenchMetric::Pcie, "Vulkan");
  auto& compute = add(gpu, BenchMetric::Fp32, "ROCm", false, {}, "HIP compiler (libhiprtc) missing");
  REQUIRE(ui.screen().find(L"ROCm") != std::wstring::npos);
  ui.key(Command::BenchDetails);
  ui.key(Command::Down);
  REQUIRE(ui.screen().find(L"libhiprtc") != std::wstring::npos);
  REQUIRE(bench::measure(gpu.tests.back().spec).displayText() == "n/a (HIP compiler (libhiprtc) missing)");
  REQUIRE(compute.calls == 0);
}

TEST_CASE("Benchmark versions follow each GPU and stay readable at narrow widths") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  for (auto metric : {BenchMetric::Pcie, BenchMetric::Fp32}) {
    add(gpu, metric, "ROCm", true, "10.2.0");
    add(gpu, metric, "Vulkan", true, "1.4.354");
    add(gpu, metric, "OpenCL", true, "2.0");
  }
  REQUIRE(gpu.tests[0].title == "ROCm 10.2.0 test");
  REQUIRE(gpu.tests[1].spec.backend == "Vulkan");
  REQUIRE(gpu.tests[1].spec.title() == "Vulkan 1.4.354 test");
  ui.view.devices.push_back({"GPU 1", "Second GPU", {}});
  add(ui.view.devices.back(), BenchMetric::Fp32, "Vulkan", true, "1.2.99");
  add(ui.view.devices.back(), BenchMetric::Fp32, "OpenCL");
  const auto screen = ui.screen(104);
  const auto top = screen.substr(0, screen.find(L"Host to GPU"));
  REQUIRE(top.find(L"ROCm 10.2.0") != std::wstring::npos);
  REQUIRE(top.find(L"Vulkan 1.4.354") != std::wstring::npos);
  REQUIRE(top.find(L"OpenCL 2.0") != std::wstring::npos);
  REQUIRE(screen.find(L"Vulkan 1.2.99") > screen.find(L"GPU 1"));
  REQUIRE(screen.find(L"Vulkan 1.2.99") != std::wstring::npos);
  REQUIRE(ui.view.devices.back().tests[1].title == "OpenCL test");
  const auto narrow = ui.screen(60);
  const auto line = narrow.find(L"Vulkan");
  REQUIRE(line != std::wstring::npos);
  REQUIRE(narrow.find(L"1.4.354") > narrow.find(L'\n', line));
  REQUIRE(narrow.find(L"1.4.354") < narrow.find(L"Host to GPU"));
  ui.key(Command::Right);
  ui.key(Command::Down);
  REQUIRE(ui.view.selected.test == 4);
  REQUIRE(ui.screen(40, 10).find(L"Vulkan 1.4.354 test") != std::wstring::npos);
}

TEST_CASE("Two reports with the same timestamp keep both sets of results") {
  namespace fs = std::filesystem;
  const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = fs::temp_directory_path() / ("ai-z-reports-" + std::to_string(unique));
  REQUIRE(fs::create_directory(dir));
  const auto prefix = (dir / "ai-z-bench-20261221-182200").string();
  const auto first = bench::saveReport(prefix, "first");
  const auto second = bench::saveReport(prefix, "second");
  REQUIRE(first);
  REQUIRE(second);
  REQUIRE(first != second);
  std::string value;
  std::ifstream(*first) >> value;
  REQUIRE(value == "first");
  std::ifstream(*second) >> value;
  REQUIRE(value == "second");
  fs::remove_all(dir);
}

TEST_CASE("Benchmark cells compare API results, with a single PCIe run for both directions") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  auto& cuda = add(gpu, BenchMetric::Pcie, "CUDA");
  auto& vk = add(gpu, BenchMetric::Pcie, "Vulkan");
  vk.perform = [] { return BenchResult{true, "raw transfer", 13.25, 9.75}; };
  add(gpu, BenchMetric::Fp32, "Vulkan");
  add(gpu, BenchMetric::Fp32, "CUDA");
  REQUIRE(!ncurses::benchGenerateHtmlReport(ui.state));
  REQUIRE(cuda.calls == 0);
  REQUIRE(vk.calls == 0);
  ui.key(Command::Right);
  REQUIRE(ui.view.selected.test == 1);
  ncurses::benchRun(ui.worker, ui.view, false);
  ui.worker.join();
  REQUIRE(vk.calls == 1);
  REQUIRE(cuda.calls == 0);
  REQUIRE(ui.view.canExport());
  const auto text = ui.screen();
  REQUIRE(text.find(L"Host to GPU") < text.find(L"13.25"));
  REQUIRE(text.find(L"13.25") < text.find(L"GPU to host"));
  REQUIRE(text.find(L"GPU to host") < text.find(L"9.75"));
  REQUIRE(text.find(L"9.75") < text.find(L"FP32"));
  REQUIRE(text.find(L"Timelines") == std::wstring::npos);
  REQUIRE(text.find(L"Export HTML") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.view.selected.test == 2);
  ui.key(Command::Left);
  REQUIRE(ui.view.selected.test == 3);
  ncurses::benchRun(ui.worker, ui.view, false);
  ui.worker.join();
  REQUIRE(ui.screen().find(L"12.34") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"TFLOPS") != std::wstring::npos);
  REQUIRE(vk.calls == 1);
}

TEST_CASE("Benchmark progress identifies each available test before it starts") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  std::vector<std::wstring> events;
  add(gpu, BenchMetric::Pcie, "CUDA").perform = [&] {
    events.push_back(L"transfer started");
    return BenchResult{false, "driver error"};
  };
  add(gpu, BenchMetric::Fp16, "OpenCL", false);
  auto& cpu = ui.view.devices.emplace_back(BenchDevice{"CPU", "Example CPU", {}});
  add(cpu, BenchMetric::Memory, "CPU").perform = [&] {
    events.push_back(L"copy started");
    return BenchResult{true, "ok", 25.0};
  };

  ncurses::benchRun(ui.worker, ui.view, true, [&] { events.push_back(benchmarkProgressText(ui.view)); });
  ui.worker.join();
  REQUIRE(events.size() == 5);
  REQUIRE(events[0] == L"Running  1/2   GPU 0  CUDA test");
  REQUIRE(events[1] == L"transfer started");
  REQUIRE(events[2] == L"Running  2/2   CPU test");
  REQUIRE(events[3] == L"copy started");
  REQUIRE(events[4].empty());
}

TEST_CASE("Command-line benchmarks print the full results table without interactive controls") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  auto& transfer = add(gpu, BenchMetric::Pcie, "CUDA");
  transfer.perform = [] { return BenchResult{true, "transfer", 13.25, 9.75}; };
  auto& missing = add(gpu, BenchMetric::Pcie, "OpenCL", false);
  add(gpu, BenchMetric::Fp16, "CUDA");
  add(gpu, BenchMetric::Fp16, "Vulkan", true, "1.4.329").perform = [] {
    return BenchResult{true, "emulated", 14900, std::nullopt, true};
  };
  add(gpu, BenchMetric::Fp16, "OpenCL").perform = [] { return BenchResult{false, "driver error"}; };
  for (int i = 1; i <= 6; ++i) {
    auto& next = ui.view.devices.emplace_back(BenchDevice{"GPU " + std::to_string(i), "Example", {}});
    add(next, BenchMetric::Fp32, "CUDA");
  }
  auto& cpu = ui.view.devices.emplace_back(BenchDevice{"CPU", "Example CPU", {}});
  add(cpu, BenchMetric::Memory, "CPU");
  ncurses::benchRun(ui.worker, ui.view, true);
  ui.worker.join();

  const auto text = benchmarkResultsText(ui.view, 80);
  for (std::size_t start = 0; start < text.size();) {
    const auto end = text.find(L'\n', start);
    REQUIRE(end != text.npos);
    REQUIRE(end - start <= 80);
    start = end + 1;
  }
  REQUIRE(transfer.calls == 1);
  REQUIRE(missing.calls == 0);
  REQUIRE(text.find(L"Host to GPU") < text.find(L"13.25"));
  REQUIRE(text.find(L"13.25") < text.find(L"GPU to host"));
  REQUIRE(text.find(L"GPU to host") < text.find(L"9.75"));
  REQUIRE(text.find(L"9.75") < text.find(L"FP16"));
  REQUIRE(text.find(L"Vulkan 1.4.329") != text.npos);
  REQUIRE(text.find(L"12.34") < text.find(L"14.90*"));
  REQUIRE(text.find(L"14.90*") < text.find(L"Failed"));
  REQUIRE(text.find(L"Failed") < text.find(L"GPU 6"));
  REQUIRE(text.find(L"GPU 6") < text.find(L"Example CPU"));
  for (auto token : {L"TFLOPS", L"GB/s", L"Memory bandwidth", L"Complete  11/11", L"Failed 1",
                     L"* emulated", L"1 hidden"})
    REQUIRE(text.find(token) != text.npos);
  for (auto token : {L"Run all", L"Export HTML", L"> ", L"Esc", L"\x1b"})
    REQUIRE(text.find(token) == text.npos);
}

TEST_CASE("GPU memory rows run individually and retain the selected API") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  for (auto metric : {BenchMetric::VramRead, BenchMetric::VramWrite, BenchMetric::VramCopy}) {
    add(gpu, metric, "CUDA");
    auto& vk = add(gpu, metric, "Vulkan");
    add(gpu, metric, "OpenCL");
    vk.perform = [] { return BenchResult{true, "244.50 GB/s", 244.50}; };
  }
  ui.key(Command::Right);
  ui.key(Command::Down);
  REQUIRE(ui.view.selected.test == 4);
  ncurses::benchRun(ui.worker, ui.view, false);
  ui.worker.join();
  REQUIRE(ui.view.total == 1);
  const auto table = ui.screen();
  REQUIRE(table.find(L"VRAM Read") < table.find(L"> VRAM Write"));
  REQUIRE(table.find(L"> VRAM Write") < table.find(L"244.50"));
  REQUIRE(table.find(L"244.50") < table.find(L"VRAM Copy"));
  REQUIRE(table.find(L"GB/s") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.view.selected.test == 7);
  const auto compact = ui.screen(40, 10);
  REQUIRE(compact.find(L"> VRAM C") != std::wstring::npos);
  REQUIRE(compact.find(L"244.50") != std::wstring::npos);
  REQUIRE(compact.find(L"CUDA") == std::wstring::npos);
  for (int i = 0; i < 3; ++i) ui.key(Command::Up);
  REQUIRE(ui.view.selected.test == -1);
  REQUIRE(ui.screen(40, 10).find(L"244.50") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.view.selected.test == 1);
}

TEST_CASE("Benchmark details show unavailable tests without making them runnable") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  auto& hip = add(gpu, BenchMetric::Fp16, "HIP");
  auto& missing = add(gpu, BenchMetric::Fp32, "OpenCL", false);
  hip.perform = [] { return BenchResult{true, "14900 GFLOPS", 14900, std::nullopt, true}; };
  ui.view.devices.push_back({"CPU", "Example CPU", {}});
  auto& cpu = add(ui.view.devices.back(), BenchMetric::Memory, "ONNX");
  REQUIRE(ui.screen().find(L"OpenCL") == std::wstring::npos);
  ui.key(Command::BenchDetails);
  REQUIRE(ui.screen().find(L"OpenCL") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"n/a") != std::wstring::npos);
  ui.key(Command::Down);
  ncurses::benchRun(ui.worker, ui.view, false);
  REQUIRE(!ui.worker.joinable());
  ui.key(Command::BenchDetails);
  ui.key(Command::Toggle);
  REQUIRE(ui.screen().find(L"FP16") == std::wstring::npos);
  ncurses::benchRun(ui.worker, ui.view, true);
  ui.worker.join();
  REQUIRE(hip.calls == 1);
  REQUIRE(cpu.calls == 1);
  REQUIRE(missing.calls == 0);
  REQUIRE(ui.view.total == 2);
  REQUIRE(ui.view.completed == 2);
  ncurses::benchRun(ui.worker, ui.view, false);
  REQUIRE(!ui.worker.joinable());
  REQUIRE(ui.screen().find(L"14.90*") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.screen().find(L"emulated") != std::wstring::npos);
}

TEST_CASE("Hiding unsupported backends keeps the selected metric and notices stay readable") {
  ScreenTest ui;
  add(ui.view.devices.front(), BenchMetric::Fp16, "CUDA");
  ui.view.devices.push_back({"GPU 1", "Second card", {}});
  auto& gpu = ui.view.devices.back();
  add(gpu, BenchMetric::Pcie, "HIP");
  add(gpu, BenchMetric::Fp32, "HIP");
  add(gpu, BenchMetric::Fp32, "OpenCL", false);
  ui.key(Command::BenchDetails);
  ui.key(Command::Down);
  ui.key(Command::Down);
  ui.key(Command::Down);
  ui.key(Command::Right);
  REQUIRE(ui.view.selected.test == 2);
  ui.key(Command::BenchDetails);
  REQUIRE(ui.view.selected.device == 1);
  REQUIRE(ui.view.selected.test == 1);
  ui.key(Command::Up);
  ui.key(Command::BenchDetails);
  REQUIRE(ui.screen(32, 10).find(L"RX and TX run together") != std::wstring::npos);
  ui.view.notice = L"Saved  /home/example/ai-z-bench-20260601-120000.html";
  const auto text = ui.screen(40, 10);
  REQUIRE(text.find(L"Saved  /home/example/") != std::wstring::npos);
  REQUIRE(text.find(L"ai-z-bench-20260601-120000.html") != std::wstring::npos);
  REQUIRE(text.find(L"Esc Back") != std::wstring::npos);
}

TEST_CASE("Stopping benchmarks finishes the active call and keeps partial results") {
  using namespace std::chrono_literals;
  std::promise<void> finish;
  auto gate = finish.get_future();
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  auto& first = add(gpu, BenchMetric::Fp32, "CUDA");
  auto& last = add(gpu, BenchMetric::Fp64, "CUDA");
  first.perform = [&] {
    gate.wait_for(5s);
    return BenchResult{true, "ok", 2000};
  };
  ncurses::benchRun(ui.worker, ui.view, true);
  const auto running = ui.screen();
  ui.key(Command::Back);
  const auto stopping = ui.screen();
  ncurses::benchRun(ui.worker, ui.view, true);
  const auto path = ncurses::benchGenerateHtmlReport(ui.state);
  finish.set_value();
  ui.worker.join();
  REQUIRE(!path);
  REQUIRE(running.find(L"Esc Stop") != std::wstring::npos);
  REQUIRE(running.find(L"GPU 0  CUDA test") != std::wstring::npos);
  REQUIRE(stopping.find(L"Stopping") != std::wstring::npos);
  REQUIRE(ui.state.screen == Screen::Benchmarks);
  REQUIRE(ui.screen().find(L"Stopped  1/2") != std::wstring::npos);
  REQUIRE(ui.view.canExport());
  REQUIRE(first.calls == 1);
  REQUIRE(last.calls == 0);
  ui.key(Command::Back);
  REQUIRE(ui.state.screen == Screen::Overview);
}

TEST_CASE("Benchmark selection stays visible across devices, small windows and failing tests") {
  ScreenTest ui;
  add(ui.view.devices.front(), BenchMetric::Fp32, "HIP", false);
  ui.view.selected = {};
  REQUIRE(ui.screen().find(L"No available tests") != std::wstring::npos);
  ui.key(Command::BenchDetails);
  REQUIRE(ui.screen().find(L"n/a") != std::wstring::npos);
  ui.key(Command::BenchDetails);
  for (int d = 1; d <= 5; ++d) {
    ui.view.devices.push_back({"GPU " + std::to_string(d), "Card", {}});
    auto& device = ui.view.devices.back();
    add(device, BenchMetric::Pcie, "HIP");
    add(device, BenchMetric::Fp32, "HIP");
    auto& test = add(device, BenchMetric::Int8, "HIP");
    test.perform = []() -> BenchResult { throw std::runtime_error("driver error"); };
  }
  for (int n = 0; n < 30; ++n) ui.key(Command::Down);
  REQUIRE(ui.view.selected.device == 5);
  REQUIRE(ui.view.selected.test == 2);
  ncurses::benchRun(ui.worker, ui.view, false);
  ui.worker.join();
  for (int width : {40, 52, 80, 120}) {
    const auto text = ui.screen(width, 9);
    REQUIRE(text.find(L"GPU 5") != std::wstring::npos);
    REQUIRE(text.find(L"> INT8") != std::wstring::npos);
    REQUIRE(text.find(L"Failed") != std::wstring::npos);
    REQUIRE(text.find(L"driver error") != std::wstring::npos);
  }
}

}  // namespace

TEST_CASE("Throwing availability and failure diagnostics cannot stop later measurements") {
  ScreenTest ui;
  auto& gpu = ui.view.devices.front();
  for (bool failProbe : {true, false}) {
    auto test = std::make_unique<TestBench>();
    test->available = false;
    test->failProbe = failProbe;
    test->failReason = !failProbe;
    auto& entry = gpu.tests.emplace_back(BenchSpec{BenchMetric::Fp32, "Broken", std::move(test)});
    REQUIRE(!entry.available);
    REQUIRE(entry.unavailableReason == (failProbe ? "probe failed" : "provider failed"));
    const auto row = bench::measure(entry.spec);
    REQUIRE(!row.available);
    REQUIRE(row.outcome.summary == entry.unavailableReason);
  }
  auto& working = add(gpu, BenchMetric::Memory, "CPU");
  ncurses::benchRun(ui.worker, ui.view, true);
  ui.worker.join();
  REQUIRE(working.calls == 1);
  REQUIRE(gpu.tests.back().result->ok);
}

TEST_CASE("Windows measurement JSON preserves native units, both directions and distinct results") {
  BenchReport report;
  report.rows.push_back({"GPU0 - Example", true, {}});
  for (const BenchMeasurement& measurement : {
           BenchMeasurement{BenchMetric::Pcie, "CUDA", "12", true, {true, "both", 12, 15, false, "A & \"B\""}},
           BenchMeasurement{BenchMetric::GemmInt8, "CUDA", "", true, {true, "emulated", 3450, {}, true}},
           BenchMeasurement{BenchMetric::Fp32, "OpenCL", "", true, {false, "reset"}},
           BenchMeasurement{BenchMetric::Memory, "CPU", "", false, {false, "offline"}}}) {
    report.rows.push_back({"title", false, measurement.displayText(), measurement});
  }
  auto json = winbridge::benchmarkJson(report, 123);
  REQUIRE(json["schemaVersion"] == 1);
  REQUIRE(json["generatedMs"] == 123);
  const auto& tests = json["devices"][0]["tests"];
  REQUIRE(tests[0]["rate"] == 12);
  REQUIRE(tests[0]["tx"] == 15);
  REQUIRE(tests[0]["family"] == "MemoryTransfers");
  REQUIRE(tests[0]["unit"] == "GB/s");
  REQUIRE(tests[1]["family"] == "ComputeTests");
  REQUIRE(tests[1]["unit"] == "GOPS");
  REQUIRE(tests[1]["rate"] == 3450);
  REQUIRE(tests[1]["emulated"] == true);
  REQUIRE(tests[1]["status"] == "measured");
  REQUIRE(tests[2]["status"] == "failed");
  REQUIRE(tests[2]["unit"] == "GFLOPS");
  REQUIRE(tests[3]["status"] == "unavailable");
  REQUIRE(!tests[3].contains("rate"));
  const auto html = bench::renderReport(report.rows, {}, 1);
  REQUIRE(html.find("data-tx=\"15\"") != std::string::npos);
  REQUIRE(html.find("data-status=\"failed\"") != std::string::npos);
  REQUIRE(html.find("data-family=\"MemoryTransfers\"") != std::string::npos);
  REQUIRE(html.find("data-workload=\"A &amp; &quot;B&quot;\"") != std::string::npos);
}
