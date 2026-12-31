#pragma once

#include "benchmark_metric.h"
#include <aiz/bench/report.h>

namespace aiz::bench {

template<class Field>
void measurementFields(const BenchMeasurement& m, Field field) {
  const auto metric = describe(m.metric);
  field("metric", metric.name);
  field("category", categoryKey(metric.category));
  field("backend", m.backend);
  field("version", m.version);
  field("family", metric.memory() ? "MemoryTransfers" : "ComputeTests");
  field("unit", metric.unit());
  field("status", !m.available ? "unavailable" : m.outcome.ok ? "measured" : "failed");
  field("emulated", m.outcome.emulated);
  field("workload", m.outcome.workload);
  if (m.outcome.rate) field("rate", *m.outcome.rate);
  if (m.outcome.txGBps) field("tx", *m.outcome.txGBps);
}

}  // namespace aiz::bench
