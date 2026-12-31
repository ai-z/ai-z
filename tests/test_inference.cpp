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

TEST_CASE("Radiance reports live committed tokens independently of completed requests") {
  Samples samples;
  const std::string body = R"(vllm:generation_tokens_total 111
vllm:prompt_tokens_total 6000
radiance:decode_tokens_per_second 181.2
radiance:prefill_tokens_per_second 0
vllm:num_requests_running 1
vllm:num_requests_waiting 0
vllm:kv_cache_usage_perc{engine="0"} 0.67
vllm:gpu_cache_usage_perc{engine="0"} 0.55
vllm:cache_config_info{model_name="Qwen4-35B-A3B",cache_dtype="i8"} 1
radiance:kv_cache_max_tokens 500008
radiance:kv_cache_max_bytes 5368709120
vllm:prefix_cache_queries_total 1000
vllm:prefix_cache_hits_total 967
vllm:gpu_prefix_cache_hit_rate 0.87
radiance:draft_tokens_total 400
radiance:draft_accepted_total 208
vllm:request_success_total{finished_reason="stop"} 4
vllm:request_success_total{finished_reason="length"} 2
vllm:num_preemptions_total 0
)";
  InferenceTelemetry first, second, idle;
  REQUIRE(readMetrics(body + "radiance:decode_tokens_total 200\nradiance:prefill_tokens_total 400", 4, samples, first));
  REQUIRE(first.engine == "Radiance");
  REQUIRE(first.generation == 181.2);
  REQUIRE(first.prompt == 0);
  REQUIRE(first.kvPct == 67);
  REQUIRE(first.kvType == "i8");
  REQUIRE(first.kvMaxTokens == 500008);
  REQUIRE(first.kvMaxGiB == 5);
  REQUIRE(!first.contextUsed);
  REQUIRE(first.prefixHitPct == 96.7);
  REQUIRE(first.draftAcceptedPct == 52);
  REQUIRE(first.requests == 6);
  REQUIRE(first.preemptions == 0);
  const auto next = body + "radiance:decode_tokens_total 562\nradiance:prefill_tokens_total 642";
  REQUIRE(readMetrics(next, 6, samples, second));
  REQUIRE(second.generation == 181);
  REQUIRE(second.prompt == 121);
  REQUIRE(second.promptTokens == 6000);
  REQUIRE(second.outputTokens == 562);
  REQUIRE(readMetrics(next, 7, samples, idle));
  REQUIRE(idle.generation == 0);
  REQUIRE(idle.prompt == 0);
}

TEST_CASE("Inference server means pool observations, reject partial series and preserve measured zero") {
  Samples samples;
  InferenceTelemetry row;
  REQUIRE(readMetrics(R"(vllm:time_to_first_token_seconds_sum{engine="0"} 1
vllm:time_to_first_token_seconds_count{engine="0"} 1
vllm:time_to_first_token_seconds_sum{engine="1"} 1
vllm:time_to_first_token_seconds_count{engine="1"} 3
vllm:inter_token_latency_seconds_sum 0.5
vllm:inter_token_latency_seconds_count 100
vllm:time_per_output_token_seconds_sum 20
vllm:time_per_output_token_seconds_count 100
vllm:request_queue_time_seconds_sum 0
vllm:request_queue_time_seconds_count 9
vllm:e2e_request_latency_seconds_sum 14
vllm:e2e_request_latency_seconds_count 7
vllm:prefix_cache_queries_total 0
vllm:prefix_cache_hits_total 0
vllm:spec_decode_num_draft_tokens_total 50
vllm:spec_decode_num_accepted_tokens_total 0
)", 3, samples, row));
  REQUIRE(row.engine == "vLLM");
  REQUIRE(!row.ttftMs);
  REQUIRE(row.meanFirstMs == 500);
  REQUIRE(row.meanTokenMs == 5);
  REQUIRE(row.meanQueueMs == 0);
  REQUIRE(row.meanRequestMs == 2000);
  REQUIRE(row.requests == 7);
  REQUIRE(!row.prefixHitPct);
  REQUIRE(row.draftAcceptedPct == 0);
  InferenceTelemetry invalid;
  REQUIRE(readMetrics(R"(vllm:time_to_first_token_seconds_sum{engine="0"} 1
vllm:time_to_first_token_seconds_count{engine="1"} 1
vllm:prefix_cache_queries_total 50
vllm:prefix_cache_hits_total 60
radiance:draft_acceptance_ratio 1.4
radiance:draft_acceptance_ratio{engine="a"} 0.5
radiance:draft_acceptance_ratio{engine="b"} 0.7
radiance:kv_cache_max_tokens{model_name="a"} 4096
radiance:kv_cache_max_tokens{model_name="b"} 8192
)", 4, samples, invalid));
  REQUIRE(!invalid.meanFirstMs);
  REQUIRE(!invalid.prefixHitPct);
  REQUIRE(!invalid.draftAcceptedPct);
  REQUIRE(!invalid.kvMaxTokens);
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
  std::optional<double> limit;
  REQUIRE(modelName(R"({"data":[{"id":"Qwen4-35B-A3B","max_model_len":500000}]})", false, &limit) == "Qwen4-35B-A3B");
  REQUIRE(limit == 500000);
  REQUIRE(modelName("broken", false, &limit).empty());
  REQUIRE(!limit);
  REQUIRE(modelName(std::string(2048, '['), false).empty());
  REQUIRE(validEndpoint("http://127.0.0.1:8080"));
  REQUIRE(baseEndpoint("http://metrics/") == "http://metrics");
  REQUIRE(baseEndpoint("https://example.org/inference/metrics/") == "https://example.org/inference");
  InferenceConfig invalid;
  invalid.endpoint = "http://user:pass@example.org";
  REQUIRE(!testEndpoint(invalid).ok);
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
  LogReadings last;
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
  const std::vector<aiz::platform::ProcessInfo> loader = {{42, "ld-linux-x86-64"}};
  std::ofstream(proc / "cmdline") << "/lib/ld-linux-x86-64.so.2" << '\0' << "--library-path" << '\0'
                                 << "/opt/lib" << '\0' << "/opt/radiance/bin/radiance" << '\0'
                                 << "--config" << '\0' << "model.yaml" << '\0';
  found = discover(loader, root, true);
  REQUIRE(found.size() == 1);
  REQUIRE(found.front().engine == "Radiance");
  REQUIRE(found.front().metrics);
  REQUIRE(!found.front().slots);
  REQUIRE(found.front().endpoint == "http://127.0.0.1:8000");
  std::ofstream(proc / "cmdline") << "ld-linux-x86-64.so.2" << '\0' << "other" << '\0' << "radiance" << '\0';
  REQUIRE(discover(loader, root, true).empty());
  std::ofstream(proc / "cmdline") << "radiance" << '\0' << "--port=8000" << '\0';
  REQUIRE(discover({{42, "radiance"}}, root, false).size() == 1);
  fs::remove_all(root);
}
#endif

TEST_CASE("A server restart resets slot counters, retry delays and the cached model") {
  int incarnation = 1, decoded = 10, modelQueries = 0;
  bool slotsAvailable = true;
  Monitor monitor([&](const std::string& url, std::stop_token) -> std::string {
    if (url.ends_with("/metrics"))
      return "process_start_time_seconds " + std::to_string(incarnation) + "\nllamacpp:requests_processing 1\n";
    if (url.ends_with("/slots") && slotsAvailable)
      return R"([{"id":0,"id_task":1,"is_processing":true,"n_decoded":)" + std::to_string(decoded) + "}]";
    if (url.ends_with("/v1/models")) {
      ++modelQueries;
      return incarnation == 1 ? R"({"data":[{"id":"old","max_model_len":4096}]})"
                              : R"({"data":[{"id":"new"}]})";
    }
    return {};
  });
  InferenceConfig cfg;
  cfg.discover = cfg.logs = false;
  cfg.endpoint = "http://localhost:8080";
  auto poll = [&] {
    const auto rows = monitor.sample(cfg);
    REQUIRE(rows.size() == 1);
    return rows.front();
  };
  const auto first = poll();
  REQUIRE(!first.generation);
  REQUIRE(first.model == "old");
  REQUIRE(first.modelLimit == 4096);
  ++incarnation;
  decoded = 120;
  const auto next = poll();
  REQUIRE(!next.generation);
  REQUIRE(next.model == "new");
  REQUIRE(!next.modelLimit);
  decoded = 125;
  REQUIRE(poll().generation.value_or(0) > 0);
  REQUIRE(modelQueries == 2);
  slotsAvailable = false;
  REQUIRE(poll().source == "metrics");
  ++incarnation;
  slotsAvailable = true;
  decoded = 1;
  const auto restarted = poll();
  REQUIRE(restarted.source == "slots + metrics");
  REQUIRE(!restarted.generation);
  REQUIRE(modelQueries == 3);
}

TEST_CASE("A missing metrics scrape cannot hide a restart from slot history") {
  SlotHistory history;
  REQUIRE(!history.observeStart(1));
  history.samples.generation["0/1"] = 100;
  REQUIRE(!history.observeStart({}));
  REQUIRE(history.observeStart(2));
  REQUIRE(history.samples.generation.empty());
}

TEST_CASE("llama.cpp log readings keep only reported allocations and layer assignments for the active load") {
  using Kind = aiz::ModelMemory::Kind;
  LogReadings log;
  const auto& memory = log.memory;
  log.parse("srv    load_model: loading model '/private/model.gguf'");
  log.parse("0.00.01.345 D load_tensors: layer   0 assigned to device CPU, is_swa = 0");
  log.parse("load_tensors: layer   2 assigned to device CUDA1, is_swa = 1");
  log.parse("load_tensors: offloaded 2/3 layers to GPU");
  log.parse("load_tensors:   CPU_Mapped model buffer size =  512.00 MiB");
  log.parse("load_tensors:        CUDA1 model buffer size = 2048.00 MiB");
  log.parse("load_tensors:        CUDA1 model buffer size =  512.00 MiB");
  log.parse("llama_kv_cache:      CUDA1 KV buffer size =  256.00 MiB\r");
  log.parse("llama_context: CUDA_Host  output buffer size = 0.00 MiB");
  log.parse("llama_context: CUDA1 compute buffer size = 128 MiB");
  log.parse("sched_reserve: CUDA1 compute buffer size = 256 MiB");
  log.parse("srv          main: model loaded");
  REQUIRE(memory.layers.size() == 2);
  REQUIRE(memory.layers.at(0) == "CPU");
  REQUIRE(memory.layers.at(2) == "CUDA1");
  REQUIRE(memory.offloaded.has_value());
  REQUIRE(memory.offloaded->first == 2);
  REQUIRE(memory.offloaded->second == 3);
  REQUIRE(memory.buffers.size() == 3);
  REQUIRE(memory.buffers.at("CPU_Mapped").at(Kind::Weights) == 0.5);
  REQUIRE(memory.buffers.at("CUDA1").at(Kind::Weights) == 2.5);
  REQUIRE(memory.buffers.at("CUDA1").at(Kind::Kv) == 0.25);
  REQUIRE(memory.buffers.at("CUDA1").at(Kind::Compute) == 0.25);
  REQUIRE(memory.buffers.at("CUDA_Host").at(Kind::Output) == 0);
  REQUIRE(memory.events.front().kind == Kind::Loading);
  REQUIRE(memory.events.back().kind == Kind::Ready);
  log.parse("srv handle_sleeping_state: server is entering sleeping state");
  REQUIRE(memory.events.back().kind == Kind::Unloaded);
  REQUIRE(memory.buffers.empty());
  REQUIRE(memory.layers.empty());
  REQUIRE(!memory.offloaded);
  log.parse("llm_load_tensors: Vulkan0 model buffer size = 64 MiB");
  log.parse("srv    load_model: loading model 'another.gguf'");
  REQUIRE(memory.buffers.empty());
  for (int i = 0; i < 100; ++i) log.parse("llama_context: ROCm0 compute buffer size = 12 MiB");
  REQUIRE(memory.events.size() == 16);
  REQUIRE(memory.events.front().backend == "ROCm0");
}

TEST_CASE("Malformed memory logs cannot supply raw text, invalid sizes or fictitious layers") {
  LogReadings log;
  log.parse("user: load_tensors: CUDA0 model buffer size = 1024 MiB");
  log.parse("load_tensors: /secret/path model buffer size = 512 MiB");
  log.parse("load_tensors: CUDA0 model buffer size = 1 GiB");
  log.parse("llama_kv_cache: CUDA0 KV buffer size = nan MiB");
  log.parse("llama_kv_cache: CUDA0 KV buffer size = -3 MiB");
  log.parse("llama_context: CUDA1 compute buffer size = 1e99 MiB");
  log.parse("load_tensors: offloaded 40/32 layers to GPU");
  log.parse("load_tensors: layer 999999 assigned to device CUDA0");
  log.parse("load_tensors: layer 1 assigned to device CUDA\x1b[10m");
  log.parse("load_tensors: layer 2 assigned to device ");
  REQUIRE(log.memory.empty());
  log.parse("load_tensors: offloaded 0/32 layers to GPU");
  REQUIRE(log.memory.offloaded.has_value());
  REQUIRE(log.memory.offloaded->first == 0);
  REQUIRE(log.memory.layers.empty());
}

TEST_CASE("A file-only memory source follows complete records and drops old allocations on rotation and gaps") {
  namespace fs = std::filesystem;
  const auto path = fs::temp_directory_path() / ("aiz-memory-" +
      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".log");
  InferenceConfig cfg;
  cfg.discover = false;
  cfg.logFile = path.string();
  Monitor monitor;
  std::ofstream(path) << "load_tensors:    CUDA0 model buffer size = 1024.00";
  REQUIRE(monitor.sample(cfg).at(0).memory.empty());
  std::ofstream(path, std::ios::app) << " MiB\n";
  auto server = monitor.sample(cfg).at(0);
  REQUIRE(server.source == "file");
  REQUIRE(server.memory.buffers.at("CUDA0").at(aiz::ModelMemory::Kind::Weights) == 1);
  REQUIRE(monitor.sample(cfg).at(0).memory.events.size() == 1);
  std::ofstream(path, std::ios::app) << std::string(132 * 1024, '.') << "\n";
  REQUIRE(monitor.sample(cfg).at(0).memory.empty());
  std::ofstream(path, std::ios::app) << "llama_kv_cache_init: CPU KV buffer size = 10 MiB\n";
  REQUIRE(monitor.sample(cfg).at(0).memory.buffers.size() == 1);
#if defined(AI_Z_PLATFORM_LINUX)
  fs::rename(path, path.string() + ".old");
  std::ofstream(path) << "load_tensors: CPU_Mapped model buffer size = 768 MiB\n";
  const auto rotated = monitor.sample(cfg).at(0);
  REQUIRE(rotated.memory.buffers.contains("CPU_Mapped"));
  REQUIRE(!rotated.memory.buffers.contains("CPU"));
  fs::remove(path.string() + ".old");
#endif
  std::ofstream(path) << "nothing\n";
  REQUIRE(monitor.sample(cfg).at(0).memory.empty());
  cfg.logs = false;
  REQUIRE(monitor.sample(cfg).empty());
  fs::remove(path);
}

TEST_CASE("llama.cpp KV usage is an optional ratio independent of active slot context") {
  Samples samples;
  InferenceTelemetry row;
  REQUIRE(readMetrics("llamacpp:kv_cache_usage_ratio 0.25", 1, samples, row));
  REQUIRE(row.engine == "llama.cpp");
  REQUIRE(row.kvPct == 25);
  REQUIRE(!row.contextUsed);
  InferenceTelemetry zero, invalid;
  REQUIRE(readMetrics("llamacpp:kv_cache_usage_ratio 0", 2, samples, zero));
  REQUIRE(zero.kvPct == 0);
  REQUIRE(!readMetrics("llamacpp:kv_cache_usage_ratio 1.1", 3, samples, invalid));
  REQUIRE(!invalid.kvPct);
}

TEST_CASE("Radiance memory gauges stay per model and report host weights separately from per-card VRAM") {
  Samples samples;
  InferenceTelemetry row;
  REQUIRE(readMetrics(R"(radiance_fleet_model_resident{model="/secret/Model A"} 1
radiance_fleet_model_parked{model="Model B"} 1
radiance_fleet_vram_bytes{model="/secret/Model A"} 2147483648
radiance_fleet_host_read_bytes{model="Model B"} 536870912
radiance_fleet_loads_total{model="/secret/Model A"} 2
radiance_fleet_unloads_total{model="/secret/Model A"} 1
radiance_fleet_vram_bytes{model="Model B"} 0
radiance_fleet_model_resident{model="Invalid"} 2
radiance_fleet_host_read_bytes{model="Other",engine="0"} 1073741824
radiance_fleet_vram_bytes 1610612736)", 1, samples, row));
  REQUIRE(row.engine == "Radiance");
  REQUIRE(row.memory.models.size() == 2);
  const auto& a = row.memory.models[0];
  const auto& b = row.memory.models[1];
  REQUIRE(a.name == "Model A");
  REQUIRE(a.serving == true);
  REQUIRE(a.vramPerGpuGiB == 2);
  REQUIRE(!a.hostWeightsGiB);
  REQUIRE(a.loads == 2);
  REQUIRE(a.unloads == 1);
  REQUIRE(b.name == "Model B");
  REQUIRE(b.parked == true);
  REQUIRE(b.vramPerGpuGiB == 0);
  REQUIRE(b.hostWeightsGiB == 0.5);
}
