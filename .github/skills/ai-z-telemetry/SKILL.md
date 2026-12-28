---
name: ai-z-telemetry
description: Add or change telemetry in AI-Z collectors, dmon, dashboards, snapshots or Python. Use for sampling, units, aggregation and history. Use ai-z-custom-views to arrange existing metrics in JSON.
---

# Add or expose a telemetry metric

## Find the data path

Check the [collectors](../../../src/aiz/metrics/) for an existing reading before adding a backend call. Follow the path for the requested output.

- The TUI and `dmon` share [`GpuReader::read`](../../../src/aiz/metrics/gpu_reader.cpp). Reuse the reader across rounds so each GPU keeps its counter baselines. The dashboard worker polls in the background and `dmon` polls at the requested interval.
- In the TUI, [`dashboard_sampling.cpp`](../../../src/aiz/tui/dashboard_sampling.cpp) collects host measurements and publishes GPU polls. [`ftxui_ui.cpp`](../../../src/aiz/tui/ftxui_ui.cpp) coordinates these workers and the [demo sampler](../../../src/aiz/tui/demo_sampler.cpp). Follow the metric to the requested renderer or timeline.
- On Linux with an NVIDIA GPU, run `AI_Z_TEST_NVML=1 ctest --test-dir build -C Release --output-on-failure` to check hardware detection during live sampling. Keep Linux NVML and ROCm SMI calls in the isolated `ai-z-probe` helper. The streaming reader keeps a helper alive for consecutive GPM measurements. Exercise missing and failing driver APIs in the isolated fixtures too.
- Trace [JSON snapshots](../../../src/aiz/snapshot/) and the [GPU sampler](../../../include/aiz/metrics/gpu_sampler.h) used by [Python](../../../python/src/bindings.cpp) separately. Update their tests and docs when their public output changes.

## Expose a metric in dmon

- In [`dmon.cpp`](../../../src/aiz/dmon.cpp), add a `field` to the relevant `metricFields()` group. The CLI, CSV, DMON history and individual `V` toggles share these definitions. Keep column names unique and stable because they identify saved preferences. Check `GpuReadOptions` in `run()` if the counter needs an optional probe. For a new group, update `groups`, help and the [CLI guide](../../../docs/cli.md#gpu-monitoring).
- Use [`test_dmon.cpp`](../../../tests/test_dmon.cpp) to check column order, units, missing readings and zero across GPUs. Verify that the device list appears once in text and stays out of CSV and `noheader` output.

## Keep metric semantics intact

- Check the source, units, and meaning before wiring a field through. Memory-controller activity is not VRAM occupancy. Convert units once and label them consistently.
- Keep unavailable data optional. Zero is a valid sample; missing custom-history samples are gaps, not zeros. Do not invent a value for an unsupported backend or device.
- Preserve per-adapter readings and the meaning of any aggregate. Never fill every adapter's history with an aggregate reading. Preserve existing fallback behavior when no backend reports the new metric.

## Custom-view changes

- Keep the [metric registry](../../../src/aiz/tui/custom_view.cpp), [live and history bindings](../../../src/aiz/tui/tui_custom_view.cpp), and [JSON schema](../../../examples/views/view.schema.json) in sync. Only percentage metrics belong in bars. If a widget accepts history, supply history at the same scope as its live reading.
- Update the relevant [bundled preset](../../../examples/views/) when it helps demonstrate the metric and document new public metric IDs in the [website guide](../../../docs/custom-views/index.md). CMake embeds the preset JSON directly.
- Extend the relevant tests (see [`test_custom_view.cpp`](../../../tests/test_custom_view.cpp)). For a per-GPU metric, use two distinct adapters and cover zero vs. unavailable where applicable. Build with the CLI enabled and preview with `--debug --view`; validate actual counter availability on real hardware separately.
