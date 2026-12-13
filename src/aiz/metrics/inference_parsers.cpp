#include "inference.h"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cmath>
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
  const auto result = std::from_chars(s.data(), s.data() + s.size(), value);
  if (result.ec != std::errc{} || result.ptr != s.data() + s.size() || !std::isfinite(value) || value < 0)
    return {};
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
  return change;
}

std::optional<double> rate(const Counters& current, const Counters& previous, double elapsed) {
  auto change = delta(current, previous);
  if (elapsed <= 0 || !change) return {};
  return *change / elapsed;
}

void add(std::optional<double>& total, double value) {
  total = total.value_or(0) + value;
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

std::string modelName(std::string_view body, bool ollama) {
  auto json = parseJson(body);
  const auto& models = field(json, ollama ? "models" : "data");
  if (!models.is_array()) return {};
  if (models.empty()) return ollama ? "No loaded models" : "";
  const auto& id = field(models.front(), ollama ? "name" : "id");
  if (!id.is_string()) return {};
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
  std::optional<double> kv;
  int kvCount = 0;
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
    else if (name == "vllm:kv_cache_usage_perc" || name == "vllm:gpu_cache_usage_perc") {
      if (*value > 1) continue;
      add(kv, *value * 100);
      ++kvCount;
    } else if (name == "vllm:time_to_first_token_seconds_sum")
      current.firstSeconds[std::string(labels)] = *value;
    else if (name == "vllm:time_to_first_token_seconds_count")
      current.firstCount[std::string(labels)] = *value;
    else if (name == "llamacpp:predicted_tokens_seconds") out.lastGeneration = value;
    else if (name == "llamacpp:prompt_tokens_seconds") out.lastPrompt = value;
    else continue;
    recognized = true;
    if (name.starts_with("vllm:")) out.engine = "vLLM";
    else if (name.starts_with("llamacpp:")) out.engine = "llama.cpp";
    else out.engine = "Prometheus";
  }
  if (current.start != previous.start) previous = {};
  if (kv) out.kvPct = *kv / kvCount;
  if (!current.generation.empty())
    out.generation = rate(current.generation, previous.generation, now - previous.time);
  out.prompt = rate(current.prompt, previous.prompt, now - previous.time);
  auto seconds = delta(current.firstSeconds, previous.firstSeconds);
  auto requests = delta(current.firstCount, previous.firstCount);
  if (seconds && requests && *requests > 0) out.ttftMs = 1000 * *seconds / *requests;
  previous = std::move(current);
  return recognized;
}

// Only retain the two numeric rates. Ignore prompts, completions, token dumps and
// unrelated log lines. llama.cpp may prepend timestamps, slot and task numbers.
void Timings::parse(std::string_view line) {
  auto marker = line.find("eval time");
  if (line.size() > 1024) return;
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
