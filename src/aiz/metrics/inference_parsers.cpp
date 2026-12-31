#include "inference.h"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace aiz::inference {
namespace {
using Json = nlohmann::json;

Json parseJson(std::string_view body) {
  try {
    return Json::parse(body, [](int depth, auto, auto&) {
      if (depth > 48) throw std::length_error("nested inference response");
      return true;
    }, false);
  } catch (const std::length_error&) {
    return {};
  }
}

const Json& field(const Json& j, const char* key) {
  static const Json empty;
  auto it = j.find(key);
  return it == j.end() ? empty : *it;
}

std::optional<double> count(const Json& j, const char* key) {
  const auto& value = field(j, key);
  if (value.is_number_integer() && value.get<double>() >= 0) return value.get<double>();
  return {};
}

std::optional<double> number(std::string_view s) {
  double value = 0;
#if defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE < 11
  // manylinux2014 ships libstdc++ 10 with integer-only from_chars. Prometheus
  // always uses a decimal point, regardless of the embedding process's locale.
  if (s.empty() || s.front() == '+') return {};
  std::istringstream input{std::string(s)};
  input.imbue(std::locale::classic());
  if (!(input >> std::noskipws >> value) || !input.eof()) return {};
#else
  const auto result = std::from_chars(s.data(), s.data() + s.size(), value);
  if (result.ec != std::errc{} || result.ptr != s.data() + s.size()) return {};
#endif
  if (!std::isfinite(value) || value < 0) return {};
  return value;
}

// A reset or change in the set of engines/requests needs a fresh baseline.
std::optional<double> delta(const Counters& current, const Counters& previous) {
  if (current.empty() || current.size() != previous.size()) return {};
  double change = 0;
  for (const auto& [key, value] : current) {
    auto it = previous.find(key);
    if (it == previous.end() || value < it->second) return {};
    change += value - it->second;
  }
  return std::isfinite(change) ? std::optional{change} : std::nullopt;
}

std::optional<double> rate(const Counters& current, const Counters& previous, double elapsed) {
  auto change = delta(current, previous);
  if (elapsed <= 0 || !std::isfinite(elapsed) || !change) return {};
  const double value = *change / elapsed;
  return std::isfinite(value) ? std::optional{value} : std::nullopt;
}

void add(std::optional<double>& total, double value) {
  total = total.value_or(0) + value;
}

std::optional<double> total(const Counters& values) {
  std::optional<double> result;
  for (const auto& [_, value] : values) add(result, value);
  return result;
}

// Pool sums and counts across matching engine series. Averaging engine
// averages gives a lightly used engine as much weight as a busy one.
bool matchingSeries(const Counters& sums, const Counters& counts) {
  if (sums.size() != counts.size()) return false;
  for (const auto& [key, _] : sums) if (!counts.contains(key)) return false;
  return true;
}

std::optional<double> ratio(const Counters& sums, const Counters& counts, double scale) {
  if (!matchingSeries(sums, counts)) return {};
  const auto count = total(counts);
  if (!count || *count <= 0) return {};
  const double value = *total(sums) / *count * scale;
  return std::isfinite(value) ? std::optional{value} : std::nullopt;
}

struct Histogram {
  Counters sums, counts;
  std::optional<double> meanMs() const { return ratio(sums, counts, 1000); }
};

// Only keep a short data type from cache_config_info. Other labels can
// contain private model paths or request-specific metadata.
std::string cacheType(std::string_view labels) {
  constexpr std::string_view key = "cache_dtype=\"";
  const auto pos = labels.find(key);
  if (pos == labels.npos || !pos || (labels[pos - 1] != ',' && labels[pos - 1] != '{')) return {};
  labels.remove_prefix(pos + key.size());
  const auto end = labels.find('"');
  if (end > 24) return {};
  const auto type = labels.substr(0, end);
  if (type.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != type.npos)
    return {};
  return std::string(type);
}

std::string displayName(std::string name) {
  // llama.cpp can return an absolute model path.
  const auto slash = name.find_last_of("/\\");
  if (slash != std::string::npos) name.erase(0, slash + 1);
  if (name.size() > 128) name.resize(128);
  for (char& ch : name) if (static_cast<unsigned char>(ch) < 32 || ch == 127) ch = ' ';
  return name;
}
}  // namespace

std::string modelName(std::string_view body, bool ollama, std::optional<double>* limit) {
  if (limit) limit->reset();
  auto json = parseJson(body);
  const auto& models = field(json, ollama ? "models" : "data");
  if (!models.is_array()) return {};
  if (models.empty()) return ollama ? "No loaded models" : "";
  const auto& id = field(models.front(), ollama ? "name" : "id");
  if (!id.is_string()) return {};
  if (limit && models.size() == 1) {
    if (auto n = count(models.front(), "max_model_len"); n && *n > 0) *limit = n;
  }
  auto name = displayName(id.get<std::string>());
  if (models.size() > 1) name += " +" + std::to_string(models.size() - 1);
  return name;
}

bool readSlots(std::string_view body, double now, Samples& previous, InferenceTelemetry& out) {
  auto slots = parseJson(body);
  if (!slots.is_array() || slots.empty()) {
    previous = {};
    return false;
  }
  Samples current;
  current.time = now;
  int active = 0;
  double used = 0, capacity = 0;
  bool context = true;
  for (const auto& slot : slots) {
    const auto& processing = field(slot, "is_processing");
    if (!processing.is_boolean()) {
      previous = {};
      return false;
    }
    if (!processing.get<bool>()) continue;
    ++active;
    const auto& next = field(slot, "next_token");
    const auto& token = next.is_array() && !next.empty() ? next.front() : next;
    auto decoded = count(token, "n_decoded");
    if (!decoded) decoded = count(slot, "n_decoded");
    if (count(slot, "id") && count(slot, "id_task")) {
      const auto key = field(slot, "id").dump() + "/" + field(slot, "id_task").dump();
      if (decoded) current.generation[key] = *decoded;
      if (auto processed = count(slot, "n_prompt_tokens_processed")) current.prompt[key] = *processed;
    }
    auto prompt = count(slot, "n_prompt_tokens");
    auto size = count(slot, "n_ctx");
    // n_prompt_tokens is the slot's current token buffer, including decoded tokens.
    if (prompt && size) {
      used += *prompt;
      capacity += *size;
    } else context = false;
  }
  out.engine = "llama.cpp";
  out.active = active;
  if (current.generation.size() != static_cast<std::size_t>(active)) current.generation.clear();
  if (current.prompt.size() != static_cast<std::size_t>(active)) current.prompt.clear();
  if (!active) out.generation = 0;
  else out.generation = rate(current.generation, previous.generation, now - previous.time);
  out.prompt = rate(current.prompt, previous.prompt, now - previous.time);
  if (context && active && capacity > 0) {
    out.contextUsed = used;
    out.contextSize = capacity;
  }
  previous = std::move(current);
  return true;
}

bool readMetrics(std::string_view body, double now, Samples& previous, InferenceTelemetry& out,
                 const InferenceConfig& cfg) {
  Samples current;
  current.time = now;
  bool recognized = false;
  Counters kv, legacyKv, prefixHits, prefixQueries, proposed, accepted;
  Histogram token, legacyToken, queue, request;
  std::optional<double> decodeGauge, prefillGauge;
  Counters draftGauges, prefixGauges;
  // Keep fleet measurements by model, even if several paths share a basename.
  // The raw label only lives for the duration of this scrape.
  std::map<std::string_view, std::size_t> fleet;
  bool radiance = false, vllm = false, llama = false;
  unsigned capacities = 0, bytes = 0;
  bool mixedTypes = false;
  while (!body.empty()) {
    auto end = body.find('\n');
    auto line = body.substr(0, end);
    body.remove_prefix(end == body.npos ? body.size() : end + 1);
    if (line.empty() || line.front() == '#') continue;
    // Spaces are legal inside quoted labels. Keep labels as series keys.
    auto split = line.find_first_of("{ \t");
    if (split == line.npos) continue;
    auto name = line.substr(0, split);
    if (line[split] == '{') {
      split = line.rfind('}');
      if (split == line.npos) continue;
      ++split;
    }
    auto labels = line.substr(name.size(), split - name.size());
    auto start = line.find_first_not_of(" \t", split);
    if (start == line.npos) continue;
    auto value = number(line.substr(start, line.find_first_of(" \t\r", start) - start));
    if (!value) continue;
    if (name == "process_start_time_seconds") {
      current.start = value;
      continue;
    }
    if (name == "vllm:generation_tokens_total" || name == "vllm:generation_tokens" ||
        (!cfg.generationCounter.empty() && name == cfg.generationCounter))
      current.generation[std::string(labels)] = *value;
    else if (name == "vllm:prompt_tokens_total" || name == "vllm:prompt_tokens" ||
             (!cfg.promptCounter.empty() && name == cfg.promptCounter))
      current.prompt[std::string(labels)] = *value;
    else if (name == "vllm:num_requests_running" || name == "llamacpp:requests_processing")
      add(out.active, *value);
    else if (name == "vllm:num_requests_waiting" || name == "llamacpp:requests_deferred")
      add(out.queued, *value);
    else if (name == "radiance_fleet_vram_bytes" || name == "radiance_fleet_host_read_bytes" ||
             name == "radiance_fleet_model_resident" || name == "radiance_fleet_model_parked" ||
             name == "radiance_fleet_loads_total" || name == "radiance_fleet_unloads_total") {
      constexpr std::string_view prefix = "{model=";
      if (!labels.starts_with(prefix) || !labels.ends_with('}') || labels.size() > 1024) continue;
      if ((name.starts_with("radiance_fleet_model_") && *value != 0 && *value != 1) ||
          (name.ends_with("_total") && *value != std::floor(*value))) continue;
      auto entry = fleet.find(labels);
      if (entry == fleet.end()) {
        if (fleet.size() >= 128) continue;
        // The quoted value uses JSON-compatible escapes. Reject extra labels
        // whose aggregation across cards or workers would be ambiguous.
        const auto id = parseJson(labels.substr(prefix.size(), labels.size() - prefix.size() - 1));
        if (!id.is_string()) continue;
        auto model = displayName(id.get<std::string>());
        if (model.empty()) continue;
        entry = fleet.emplace(labels, out.memory.models.size()).first;
        out.memory.models.emplace_back().name = std::move(model);
      }
      auto& model = out.memory.models[entry->second];
      if (name == "radiance_fleet_vram_bytes") model.vramPerGpuGiB = *value / (1ull << 30);
      else if (name == "radiance_fleet_host_read_bytes") model.hostWeightsGiB = *value / (1ull << 30);
      else if (name == "radiance_fleet_model_resident") model.serving = *value == 1;
      else if (name == "radiance_fleet_model_parked") model.parked = *value == 1;
      else if (name == "radiance_fleet_loads_total") model.loads = value;
      else model.unloads = value;
      radiance = true;
    } else if (name == "llamacpp:kv_cache_usage_ratio" && *value <= 1)
      out.kvPct = *value * 100;
    else if (name == "vllm:kv_cache_usage_perc" || name == "vllm:gpu_cache_usage_perc") {
      if (*value > 1) continue;
      (name == "vllm:kv_cache_usage_perc" ? kv : legacyKv)[std::string(labels)] = *value;
    } else if (name == "vllm:cache_config_info") {
      auto type = cacheType(labels);
      if (!out.kvType.empty() && !type.empty() && out.kvType != type) mixedTypes = true;
      if (!type.empty()) out.kvType = type;
    } else if (name == "vllm:time_to_first_token_seconds_sum")
      current.firstSeconds[std::string(labels)] = *value;
    else if (name == "vllm:time_to_first_token_seconds_count")
      current.firstCount[std::string(labels)] = *value;
    else if (name == "vllm:inter_token_latency_seconds_sum") token.sums[std::string(labels)] = *value;
    else if (name == "vllm:inter_token_latency_seconds_count") token.counts[std::string(labels)] = *value;
    else if (name == "vllm:time_per_output_token_seconds_sum") legacyToken.sums[std::string(labels)] = *value;
    else if (name == "vllm:time_per_output_token_seconds_count") legacyToken.counts[std::string(labels)] = *value;
    else if (name == "vllm:request_queue_time_seconds_sum") queue.sums[std::string(labels)] = *value;
    else if (name == "vllm:request_queue_time_seconds_count") queue.counts[std::string(labels)] = *value;
    else if (name == "vllm:e2e_request_latency_seconds_sum") request.sums[std::string(labels)] = *value;
    else if (name == "vllm:e2e_request_latency_seconds_count") request.counts[std::string(labels)] = *value;
    else if (name == "vllm:request_success_total" || name == "vllm:request_success") add(out.requests, *value);
    else if (name == "vllm:num_preemptions_total" || name == "vllm:num_preemptions") add(out.preemptions, *value);
    else if (name == "vllm:prefix_cache_hits_total" || name == "vllm:prefix_cache_hits")
      prefixHits[std::string(labels)] = *value;
    else if (name == "vllm:prefix_cache_queries_total" || name == "vllm:prefix_cache_queries")
      prefixQueries[std::string(labels)] = *value;
    else if (name == "vllm:gpu_prefix_cache_hit_rate" && *value <= 1)
      prefixGauges[std::string(labels)] = *value * 100;
    else if (name == "radiance:decode_tokens_total") current.decode[std::string(labels)] = *value;
    else if (name == "radiance:prefill_tokens_total") current.prefill[std::string(labels)] = *value;
    else if (name == "radiance:decode_tokens_per_second") add(decodeGauge, *value);
    else if (name == "radiance:prefill_tokens_per_second") add(prefillGauge, *value);
    else if (name == "radiance:kv_cache_max_tokens" && *value > 0) {
      ++capacities;
      out.kvMaxTokens = value;
    } else if (name == "radiance:kv_cache_max_bytes" && *value > 0) {
      ++bytes;
      out.kvMaxGiB = *value / (1ull << 30);
    } else if (name == "radiance:draft_tokens_total" || name == "vllm:spec_decode_num_draft_tokens_total")
      proposed[std::string(labels)] = *value;
    else if (name == "radiance:draft_accepted_total" || name == "vllm:spec_decode_num_accepted_tokens_total")
      accepted[std::string(labels)] = *value;
    else if (name == "radiance:draft_acceptance_ratio" && *value <= 1)
      draftGauges[std::string(labels)] = *value * 100;
    else if (name == "llamacpp:predicted_tokens_seconds") out.lastGeneration = value;
    else if (name == "llamacpp:prompt_tokens_seconds") out.lastPrompt = value;
    else continue;
    recognized = true;
    radiance |= name.starts_with("radiance:");
    vllm |= name.starts_with("vllm:");
    llama |= name.starts_with("llamacpp:");
  }
  if (recognized) out.engine = radiance ? "Radiance" : vllm ? "vLLM" : llama ? "llama.cpp" : "Prometheus";
  if (current.start != previous.start) previous = {};
  // Both spellings can be exported for the same engine.
  kv.merge(legacyKv);
  if (!kv.empty()) out.kvPct = *total(kv) * 100 / kv.size();
  if (mixedTypes) out.kvType.clear();
  // Per-card limits cannot be inferred from a fleet-wide sum.
  if (capacities != 1) out.kvMaxTokens.reset();
  if (bytes != 1) out.kvMaxGiB.reset();
  // A lone gauge is usable on its own. Across engines we need the token
  // counts to weight the ratios correctly.
  const auto percent = [](const Counters& hits, const Counters& attempts, const Counters& gauges) {
    if (attempts.empty() && gauges.size() == 1) return std::optional{gauges.begin()->second};
    auto pct = ratio(hits, attempts, 100);
    if (pct && *pct > 100) pct.reset();
    return pct;
  };
  out.prefixHitPct = percent(prefixHits, prefixQueries, prefixGauges);
  out.draftAcceptedPct = percent(accepted, proposed, draftGauges);
  out.meanFirstMs = ratio(current.firstSeconds, current.firstCount, 1000);
  out.meanTokenMs = token.counts.empty() ? legacyToken.meanMs() : token.meanMs();
  out.meanQueueMs = queue.meanMs();
  out.meanRequestMs = request.meanMs();
  if (!out.requests) out.requests = total(request.counts);
  out.promptTokens = total(current.prompt);
  out.outputTokens = total(current.decode.empty() ? current.generation : current.decode);

  // Radiance's compatibility counters can advance only when the request
  // finishes. Prefer tokens committed by the scheduler during this poll.
  const double elapsed = now - previous.time;
  const auto liveRate = [elapsed](const Counters& steps, const Counters& oldSteps, std::optional<double> gauge,
                                  const Counters& compatible, const Counters& oldCompatible) {
    if (auto live = rate(steps, oldSteps, elapsed)) return live;
    if (gauge || !steps.empty() || !oldSteps.empty()) return gauge;
    return rate(compatible, oldCompatible, elapsed);
  };
  out.generation = liveRate(current.decode, previous.decode, decodeGauge, current.generation, previous.generation);
  out.prompt = liveRate(current.prefill, previous.prefill, prefillGauge, current.prompt, previous.prompt);
  auto seconds = delta(current.firstSeconds, previous.firstSeconds);
  auto requests = delta(current.firstCount, previous.firstCount);
  if (seconds && requests && *requests > 0 && matchingSeries(current.firstSeconds, current.firstCount)) {
    const double ms = *seconds / *requests * 1000;
    if (std::isfinite(ms)) out.ttftMs = ms;
  }
  previous = std::move(current);
  return recognized;
}

namespace {
using Kind = ModelMemory::Kind;

std::string_view word(std::string_view& line) {
  const auto start = line.find_first_not_of(" \t\r");
  line.remove_prefix(std::min(start, line.size()));
  auto result = line.substr(0, line.find_first_of(" \t\r"));
  line.remove_prefix(result.size());
  return result;
}

std::optional<unsigned> layerNumber(std::string_view s) {
  if (s.empty()) return {};
  unsigned value = 0;
  const auto end = s.data() + s.size();
  const auto parsed = std::from_chars(s.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end || value > 4096) return {};
  return value;
}

// Only keep recognized backend names, never arbitrary log text or paths.
bool backendName(std::string_view name) {
  if (name == "CPU" || name == "CPU_Mapped" || name == "CPU_REPACK" || name == "Metal") return true;
  for (std::string_view prefix : {"CUDA", "ROCm", "HIP", "Vulkan", "SYCL", "Metal", "OpenCL", "GPU"}) {
    if (!name.starts_with(prefix)) continue;
    const auto suffix = name.substr(prefix.size());
    return suffix == "_Host" || (suffix.size() <= 3 && layerNumber(suffix).has_value());
  }
  return false;
}

void parseMemory(std::string_view line, ModelMemory& memory) {
  // Use the emitting function as well as the message. A timestamp or log
  // level can appear before it. Keep a short trail even across unloads.
  const auto colon = line.find(": ");
  if (colon == line.npos) return;
  auto function = line.substr(0, colon);
  function.remove_prefix(function.find_last_of(" \t") + 1);
  line.remove_prefix(colon + 2);
  const auto record = [&](ModelMemory::Event event) {
    if (memory.events.size() == 16) memory.events.erase(memory.events.begin());
    memory.events.push_back(std::move(event));
  };
  if (function == "load_model" || function == "main" || function == "operator()" ||
      function == "handle_sleeping_state" || function == "unload_model") {
    if (line.starts_with("model loaded")) {
      record({Kind::Ready, {}});
      return;
    }
    const bool loading = line.starts_with("loading model ");
    if (!loading && !line.starts_with("model unloaded") && !line.starts_with("server is entering sleeping state") &&
        !line.ends_with("cleaning up before exit...") && !line.starts_with("exiting due to model loading error")) return;
    memory.buffers.clear();
    memory.layers.clear();
    memory.offloaded.reset();
    record({loading ? Kind::Loading : Kind::Unloaded, {}});
    return;
  }
  const bool tensors = function == "load_tensors" || function == "llm_load_tensors";
  const bool cache = function == "llama_kv_cache" || function == "llama_kv_cache_init" ||
                     function == "llama_kv_cache_unified";
  const bool context = function == "llama_context" || function == "llama_new_context_with_model" ||
                       function == "sched_reserve" || function == "graph_reserve";
  if (!tensors && !cache && !context) return;
  const auto first = word(line);
  if (tensors && first == "layer") {
    const auto index = layerNumber(word(line));
    if (!index || word(line) != "assigned" || word(line) != "to" || word(line) != "device") return;
    auto name = word(line);
    if (name.ends_with(',')) name.remove_suffix(1);
    if (backendName(name)) memory.layers[*index] = name;
    return;
  }
  if (tensors && first == "offloaded") {
    const auto counts = word(line);
    const auto slash = counts.find('/');
    if (slash == counts.npos || word(line) != "layers" || word(line) != "to" || word(line) != "GPU") return;
    const auto count = layerNumber(counts.substr(0, slash)), total = layerNumber(counts.substr(slash + 1));
    if (count && total && *total && *count <= *total) memory.offloaded = {*count, *total};
    return;
  }
  if (!backendName(first)) return;
  const auto type = word(line);
  Kind kind;
  if (tensors && type == "model") kind = Kind::Weights;
  else if (cache && type == "KV") kind = Kind::Kv;
  else if (context && type == "compute") kind = Kind::Compute;
  else if (context && type == "output") kind = Kind::Output;
  else return;
  if (word(line) != "buffer" || word(line) != "size" || word(line) != "=") return;
  const auto mib = number(word(line));
  if (!mib || *mib > (1ull << 40) || word(line) != "MiB") return;
  const std::string backend(first);
  if (!memory.buffers.contains(backend) && memory.buffers.size() >= 64) return;
  const auto gib = *mib / 1024;
  auto& sizes = memory.buffers[backend];
  // A sharded model may log multiple buffers of the same backend type.
  // A scheduler resize reports the new workspace size, not an increment.
  if (kind == Kind::Weights || kind == Kind::Kv) sizes[kind] += gib;
  else sizes[kind] = gib;
  record({kind, backend, gib});
}
}  // namespace

void LogReadings::parse(std::string_view line) {
  if (line.size() > 1024) return;
  if (line.ends_with('\r')) line.remove_suffix(1);
  parseMemory(line, memory);
  auto marker = line.find("eval time");
  if (marker == line.npos) {
    // vLLM reports a pair of averages over its last logging interval.
    const auto throughput = [&](std::string_view key) -> std::optional<double> {
      auto pos = line.find(key);
      if (pos == line.npos) return {};
      pos += key.size();
      auto end = line.find(" tokens/s", pos);
      return end == line.npos ? std::nullopt : number(line.substr(pos, end - pos));
    };
    auto input = throughput("Avg prompt throughput: ");
    auto output = throughput("Avg generation throughput: ");
    if (input && output) {
      prompt = input;
      generation = output;
      vllm = true;
    }
    return;
  }
  const auto prefix = line.substr(0, marker);
  const bool isPrompt = prefix.ends_with("prompt ");
  if (isPrompt) marker -= 7;
  auto before = line.substr(0, marker);
  if (before.find_first_not_of(" \t") != before.npos && before.find("print_timing") == before.npos &&
      before.find("llama_perf_context_print:") == before.npos) return;
  auto suffix = line.find(" tokens per second)", marker);
  if (suffix == line.npos || line.find("ms per token,", marker) >= suffix ||
      line.find("ms /", marker) >= suffix) return;
  auto start = line.find_last_of(" \t,", suffix - 1);
  if (start == line.npos) return;
  if (auto value = number(line.substr(start + 1, suffix - start - 1))) {
    vllm = false;
    (isPrompt ? prompt : generation) = *value;
  }
}

}  // namespace aiz::inference
