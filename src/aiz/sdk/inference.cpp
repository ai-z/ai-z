// SPDX-License-Identifier: MIT
#include <aiz/sdk/sampling.h>
#include "../metrics/inference.h"
#include <stdexcept>

namespace aiz {
struct InferenceSampler::Impl {
    aiz::inference::Samples metrics_;
    aiz::inference::SlotHistory slots_;
    std::optional<double> lastTimestamp_;

    std::optional<aiz::InferenceTelemetry> sample(std::string_view metrics, std::string_view slots,
                                                  std::optional<double> timestamp) {
        using namespace std::chrono;
        if (timestamp && (!std::isfinite(*timestamp) || (lastTimestamp_ && *timestamp <= *lastTimestamp_)))
            throw std::invalid_argument("timestamp must be finite and strictly increasing");
        const double now = timestamp.value_or(duration<double>(steady_clock::now().time_since_epoch()).count());
        const bool changedClock = timestamp.has_value() != lastTimestamp_.has_value();

        // readMetrics replaces its baseline. Stage a combined scrape until we
        // know that both bodies can come from the same server.
        aiz::inference::Samples next;
        if (!changedClock) {
            if (slots.empty()) next = std::move(metrics_);
            else if (!metrics.empty()) next = metrics_;
        }
        aiz::InferenceTelemetry row;
        if (aiz::inference::readMetrics(metrics, now, next, row)) {
            if (!slots.empty() && row.engine != "llama.cpp")
                throw std::invalid_argument("slots can only be combined with llama.cpp metrics");
            row.source = "metrics";
        }
        slots_.observeStart(next.start);
        metrics_ = std::move(next);
        lastTimestamp_ = timestamp;
        if (slots.empty() || changedClock) slots_.samples = {};
        if (!slots.empty() && aiz::inference::readSlots(slots, now, slots_.samples, row)) {
            row.source = row.source.empty() ? "slots" : "slots + metrics";
        }
        if (row.source.empty()) return {};
        return row;
    }
};

InferenceSampler::InferenceSampler() : impl_(std::make_unique<Impl>()) {}
InferenceSampler::~InferenceSampler() = default;
std::optional<InferenceTelemetry> InferenceSampler::sample(std::string_view metrics, std::string_view slots,
                                                           std::optional<double> timestamp) {
  return impl_->sample(metrics, slots, timestamp);
}
}  // namespace aiz
