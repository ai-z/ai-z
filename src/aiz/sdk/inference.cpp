// SPDX-License-Identifier: MIT
#include <aiz/sdk/sampling.h>
#include "../metrics/inference.h"

#include <stdexcept>

namespace aiz {

struct InferenceSampler::Impl {
  inference::Samples metrics;
  inference::SlotHistory slots;
  std::optional<double> lastTimestamp;
};

InferenceSampler::InferenceSampler() : impl_(std::make_unique<Impl>()) {}
InferenceSampler::~InferenceSampler() = default;

std::optional<InferenceTelemetry> InferenceSampler::sample(std::string_view metrics, std::string_view slots,
                                                           std::optional<double> timestamp) {
  using namespace std::chrono;
  if (timestamp && (!std::isfinite(*timestamp) || (impl_->lastTimestamp && *timestamp <= *impl_->lastTimestamp)))
    throw std::invalid_argument("timestamp must be finite and strictly increasing");
  const double now = timestamp.value_or(duration<double>(steady_clock::now().time_since_epoch()).count());
  const bool changedClock = timestamp.has_value() != impl_->lastTimestamp.has_value();

  // readMetrics replaces its baseline. Stage a combined scrape until we
  // know that both bodies can come from the same server.
  inference::Samples next;
  if (!changedClock) {
    if (slots.empty()) next = std::move(impl_->metrics);
    else if (!metrics.empty()) next = impl_->metrics;
  }
  InferenceTelemetry row;
  if (inference::readMetrics(metrics, now, next, row)) {
    if (!slots.empty() && row.engine != "llama.cpp")
      throw std::invalid_argument("slots can only be combined with llama.cpp metrics");
    row.source = "metrics";
  }
  impl_->slots.observeStart(next.start);
  impl_->metrics = std::move(next);
  impl_->lastTimestamp = timestamp;
  if (slots.empty() || changedClock) impl_->slots.samples = {};
  if (!slots.empty() && inference::readSlots(slots, now, impl_->slots.samples, row)) {
    row.source = row.source.empty() ? "slots" : "slots + metrics";
  }
  if (row.source.empty()) return {};
  return row;
}

}  // namespace aiz
