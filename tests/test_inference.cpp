#include "test_framework.h"
#include "../src/aiz/metrics/inference.h"

#include <chrono>
#include <fstream>

using namespace aiz::inference;
using aiz::InferenceConfig;
using aiz::InferenceTelemetry;

TEST_CASE("llama.cpp slot rates distinguish idle, missing samples and task changes") {
  Samples samples;
  auto poll = [&](std::string_view body, double time) {
    InferenceTelemetry row;
    REQUIRE(readSlots(body, time, samples, row));
    return row;
  };
  auto idle = poll(R"([{"id":0,"is_processing":false}])", 1);
  REQUIRE(idle.active == 0);
  REQUIRE(idle.generation == 0);
  auto first = poll(R"([{"id":0,"id_task":8,"is_processing":true,"n_prompt_tokens_processed":100,"next_token":[{"n_decoded":100}]}])", 2);
  REQUIRE(!first.generation);
  auto live = poll(R"([{"id":0,"id_task":8,"is_processing":true,"n_prompt_tokens":200,"n_ctx":8192,"n_prompt_tokens_processed":150,
                         "next_token":{"n_decoded":120}}])", 2.5);
  REQUIRE(live.active == 1);
  REQUIRE(live.generation == 40);
  REQUIRE(live.prompt == 100);
  REQUIRE(live.contextUsed == 200);
  REQUIRE(live.contextSize == 8192);
  REQUIRE(!poll(R"([{"id":0,"id_task":9,"is_processing":true,"n_decoded":145}])", 3).generation);
  REQUIRE(!poll(R"([{"id":0,"id_task":9,"is_processing":true,"n_decoded":1}])", 4).generation);
  REQUIRE(!poll(R"([{"id":0,"id_task":9,"is_processing":true}])", 5).generation);
  InferenceTelemetry invalid;
  REQUIRE(!readSlots("{}", 6, samples, invalid));
  REQUIRE(!readSlots("[null]", 7, samples, invalid));
  REQUIRE(!invalid.generation);
}

TEST_CASE("parallel slot counters are keyed by slot and task, independent of response order") {
  Samples samples;
  InferenceTelemetry row;
  REQUIRE(readSlots(R"([{"id":0,"id_task":8,"is_processing":true,"n_decoded":80},
                        {"id":1,"id_task":9,"is_processing":true,"n_decoded":1}])", 10, samples, row));
  REQUIRE(readSlots(R"([{"id":1,"id_task":9,"is_processing":true,"n_decoded":11},
                        {"id":0,"id_task":8,"is_processing":true,"n_decoded":90}])", 12, samples, row));
  REQUIRE(row.active == 2);
  REQUIRE(row.generation == 10);
  REQUIRE(!row.contextUsed);
}

TEST_CASE("vLLM counter deltas and TTFT use one interval and reset after a restart or gap") {
  Samples samples;
  auto poll = [&](std::string_view body, double time) {
    InferenceTelemetry row;
    REQUIRE(readMetrics(body, time, samples, row));
    return row;
  };
  auto first = poll(R"(# TYPE vllm:generation_tokens_total counter
process_start_time_seconds 1
vllm:generation_tokens_total{engine="0",model_name="Demo Model"} 50
vllm:generation_tokens_total{engine="1"} 100
vllm:prompt_tokens_total 1000
vllm:time_to_first_token_seconds_sum 12
vllm:time_to_first_token_seconds_count 5
)", 4);
  REQUIRE(!first.generation);
  REQUIRE(!first.prompt);
  REQUIRE(!first.ttftMs);
  auto live = poll(R"(process_start_time_seconds 1
vllm:generation_tokens_total{engine="1"} 1.3e2
vllm:generation_tokens_total{engine="0",model_name="Demo Model"} 60
vllm:prompt_tokens_total 1200
vllm:time_to_first_token_seconds_sum 12.5
vllm:time_to_first_token_seconds_count 7
vllm:num_requests_running{engine="0"} 1
vllm:num_requests_running{engine="1"} 2
vllm:num_requests_waiting 0
vllm:kv_cache_usage_perc{engine="0"} 0.7
vllm:kv_cache_usage_perc{engine="1"} 0.3
)", 6);
  REQUIRE(live.engine == "vLLM");
  REQUIRE(live.generation == 20);
  REQUIRE(live.prompt == 100);
  REQUIRE(live.active == 3);
  REQUIRE(live.queued == 0);
  REQUIRE(live.ttftMs == 250);
  REQUIRE(live.kvPct == 50);
  REQUIRE(!poll("process_start_time_seconds 2\nvllm:prompt_tokens_total 1300", 7).prompt);
  REQUIRE(!poll("process_start_time_seconds 2\nvllm:prompt_tokens_total 100", 8).prompt);
  InferenceTelemetry invalid;
  REQUIRE(!readMetrics("vllm:prompt_tokens_total NaN\nvllm:num_requests_running -2", 9, samples, invalid));
  REQUIRE(!poll("process_start_time_seconds 2\nvllm:prompt_tokens_total 200", 10).prompt);
}

TEST_CASE("Prometheus mappings and llama.cpp completed gauges never invent live generation") {
  Samples samples;
  InferenceTelemetry row;
  REQUIRE(readMetrics("llamacpp:requests_processing 1\nllamacpp:requests_deferred 0\n"
                      "llamacpp:predicted_tokens_seconds 42.5\nllamacpp:prompt_tokens_seconds 703",
                      1, samples, row));
  REQUIRE(row.lastGeneration == 42.5);
  REQUIRE(row.lastPrompt == 703);
  REQUIRE(!row.generation);
  InferenceConfig cfg;
  cfg.generationCounter = "custom_count_total";
  cfg.promptCounter = "custom_prompt_total";
  InferenceTelemetry a, b;
  REQUIRE(readMetrics("custom_count_total 15\ncustom_prompt_total 40", 2, samples, a, cfg));
  REQUIRE(readMetrics("custom_count_total 35\ncustom_prompt_total 40", 3, samples, b, cfg));
  REQUIRE(b.engine == "Prometheus");
  REQUIRE(b.generation == 20);
  REQUIRE(b.prompt == 0);
}

TEST_CASE("Inference identities omit private paths and reject invalid API replies and credential URLs") {
  REQUIRE(modelName(R"({"data":[{"id":"/home/private/model.gguf"}]})", false) == "model.gguf");
  REQUIRE(modelName(R"({"models":[{"name":"model:8b"},{"name":"model:14b"}]})", true) == "model:8b +1");
  REQUIRE(modelName(R"({"data":[{"id":1}]})", false).empty());
  REQUIRE(modelName("broken", false).empty());
  REQUIRE(modelName(std::string(2048, '['), false).empty());
  REQUIRE(validEndpoint("http://127.0.0.1:8080"));
  REQUIRE(validEndpoint("https://example.org/inference"));
  REQUIRE(!validEndpoint("file:///tmp/demo"));
  REQUIRE(!validEndpoint("https://name:pass@example.org"));
  REQUIRE(!validEndpoint("http://example.org?token=123"));
}

TEST_CASE("File timing source handles partial writes, truncation, rotation and monitoring switches") {
  namespace fs = std::filesystem;
  const auto path = fs::temp_directory_path() / ("aiz-llm-" +
      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".log");
  const std::string timing = "slot print_timing: id 0 | task 1 | eval time = 120 ms / 2 tokens ( 60 ms per token, ";
  std::ofstream(path) << "unrelated message with 45 tokens per second)\n"
                      << "slot print_timing: id 0 | task 1 | prompt eval time = 25 ms / 2 tokens "
                         "(12.50 ms per token, 80.00 tokens per second)\n"
                      << timing << "16.";
  InferenceConfig cfg;
  cfg.discover = false;
  cfg.logFile = path.string();
  Monitor monitor;
  auto rows = monitor.sample(cfg);
  REQUIRE(rows.size() == 1);
  REQUIRE(rows.front().lastPrompt == 80);
  REQUIRE(!rows.front().lastGeneration);
  std::ofstream(path, std::ios::app) << "67 tokens per second)\n";
  REQUIRE(monitor.sample(cfg).front().lastGeneration == 16.67);
  std::ofstream(path) << timing << "7.0 tokens per second)\n";
  REQUIRE(monitor.sample(cfg).front().lastGeneration == 7);
#if defined(AI_Z_PLATFORM_LINUX)
  fs::rename(path, path.string() + ".old");
  std::ofstream(path) << timing << "8.5 tokens per second)\n";
  REQUIRE(monitor.sample(cfg).front().lastGeneration == 8.5);
  fs::remove(path.string() + ".old");
#endif
  cfg.logs = false;
  REQUIRE(monitor.sample(cfg).empty());
  cfg.logs = true;
  cfg.enabled = false;
  REQUIRE(monitor.sample(cfg).empty());
  fs::remove(path);
}

TEST_CASE("Log timings accept paired vLLM averages and ignore malformed or unrelated values") {
  Timings last;
  last.parse("Avg generation throughput: 910 tokens/s");
  last.parse("user: eval time = 1 ms / 2 tokens (0.50 ms per token, 2000 tokens per second)");
  last.parse("slot print_timing: eval time = 0 ms / 0 tokens (nan ms per token, inf tokens per second)");
  REQUIRE(!last.generation);
  REQUIRE(!last.prompt);
  last.parse("INFO Avg prompt throughput: 0.0 tokens/s, Avg generation throughput: 34.5 tokens/s, Running: 1 reqs");
  REQUIRE(last.vllm);
  REQUIRE(last.generation == 34.5);
  REQUIRE(last.prompt == 0);
}

#if defined(AI_Z_PLATFORM_LINUX)
TEST_CASE("Discovery matches the listener to the server and ignores pipes and unrelated processes") {
  namespace fs = std::filesystem;
  const auto root = fs::temp_directory_path() / ("aiz-inference-proc-" +
      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  const auto proc = root / "42";
  fs::create_directories(root / "self/net");
  fs::create_directories(proc / "fd");
  std::ofstream(proc / "stat") << "42 (llama-server) S 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 1234\n";
  std::ofstream(proc / "cmdline") << "llama-server" << '\0' << "--port=8000" << '\0';
  fs::create_symlink("socket:[555]", proc / "fd/3");
  fs::create_symlink("pipe:[777]", proc / "fd/2");
  const std::vector<aiz::platform::ProcessInfo> processes = {{42, "llama-server"}};
  const auto table = root / "self/net/tcp";
  std::ofstream(table)
      << "0: 0100007F:1F40 00000000:0000 0A 0 0 0 1000 0 222\n"  // another process
      << "1: 0100007F:1F41 00000000:0000 0A 0 0 0 1000 0 555\n"  // different port
      << "2: 0100007F:1F40 00000000:0000 01 0 0 0 1000 0 555\n"; // not a listener
  REQUIRE(discover(processes, root, true).empty());
  std::ofstream(table, std::ios::app) << "3: 00000000:1F40 00000000:0000 0A 0 0 0 1000 0 555\n";
  std::ofstream(proc / "cgroup") << "0::/system.slice/example.service\n";
  auto found = discover(processes, root, true);
  REQUIRE(found.size() == 1);
  REQUIRE(found.front().start == 1234);
  REQUIRE(found.front().endpoint == "http://127.0.0.1:8000");
  REQUIRE(found.front().file.empty());
  REQUIRE(found.front().journal);
  REQUIRE(found.front().slots);
  REQUIRE(!found.front().metrics);

  std::ofstream(proc / "cmdline") << "llama-server" << '\0' << "--port" << '\0' << "8000" << '\0'
                                 << "--log-file" << '\0' << "server.log" << '\0' << "--metrics" << '\0';
  fs::create_directories(proc / "cwd");
  std::ofstream(proc / "cwd/server.log") << "test\n";
  fs::create_symlink(proc / "cwd/server.log", proc / "fd/4");
  found = discover(processes, root, true);
  REQUIRE(found.size() == 1);
  REQUIRE(found.front().file == proc / "fd/4");
  REQUIRE(found.front().metrics);
  REQUIRE(!found.front().journal);
  REQUIRE(discover(processes, root, false).front().file.empty());
  REQUIRE(discover({{42, "python3"}}, root, true).empty());
  fs::remove_all(root);
}
#endif
