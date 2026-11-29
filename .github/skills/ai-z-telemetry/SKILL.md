---
name: ai-z-telemetry
description: Add or expose an AI-Z telemetry metric, or change its sampling, units, aggregation, or history. Use the custom-view authoring skill instead when arranging existing metrics in dashboard JSON.
---

# Add or expose a telemetry metric

## Find the data path

1. Identify which output needs the metric: built-in TUI, custom views, headless snapshot, or Python. These do not all use the same sampling path.
2. Check the [collectors](../../../src/aiz/metrics/) and the [TUI sampler](../../../src/aiz/tui/ncurses_sampler.cpp) before adding a backend call. For example, NVIDIA encoder load was already sampled; exposing it in a custom view only required carrying that sample through the TUI. Reuse an existing sample rather than querying the device twice.
3. For the TUI, trace the collector or sampler into [`TelemetrySnapshot`](../../../include/aiz/tui/telemetry.h). [`ftxui_ui.cpp`](../../../src/aiz/tui/ftxui_ui.cpp) publishes live and simulated readings and updates history. Follow the metric from there to the renderer or timeline for the requested view.
4. For a public API change, trace the affected consumer separately: [headless snapshot and JSON writer](../../../src/aiz/snapshot/) or [GPU sampler](../../../include/aiz/metrics/gpu_sampler.h) and [Python bindings](../../../python/src/bindings.cpp). Update their tests and docs only if their public output changes.

## Keep metric semantics intact

- Check the source, units, and meaning before wiring a field through. Memory-controller activity is not VRAM occupancy. Convert units once and label them consistently.
- Keep unavailable data optional. Zero is a valid sample; missing custom-history samples are gaps, not zeros. Do not invent a value for an unsupported backend or device.
- Preserve per-adapter readings and the meaning of any aggregate. Never fill every adapter's history with an aggregate reading. Preserve existing fallback behavior when no backend reports the new metric.

## Custom-view changes

- Keep the [metric registry](../../../src/aiz/tui/custom_view.cpp), [live and history bindings](../../../src/aiz/tui/tui_custom_view.cpp), and [JSON schema](../../../examples/views/view.schema.json) in sync. Only percentage metrics belong in bars. If a widget accepts history, supply history at the same scope as its live reading.
- Update the relevant [bundled preset](../../../examples/views/) when it helps demonstrate the metric and document new public metric IDs in the [website guide](../../../docs/custom-views/index.md). CMake embeds the preset JSON directly.
- Extend the relevant tests (see [`test_custom_view.cpp`](../../../tests/test_custom_view.cpp)). For a per-GPU metric, use two distinct adapters and cover zero vs. unavailable where applicable. Build with the CLI enabled and preview with `--debug --view`; validate actual counter availability on real hardware separately.
