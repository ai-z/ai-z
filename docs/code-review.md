# AI-Z engineering review from 31 July 2026

This is a historical record of the working tree on 31 July, including uncommitted changes. The original findings and line references below describe that snapshot. Use the checks below to assess current builds.

## Follow-up on 28 December 2026

| July finding | Current behavior and regression checks |
| --- | --- |
| TUI races, shutdown and delayed hardware detection | Workers sample outside the state lock. Stop requests wake timed waits. [Worker tests](../tests/test_tui_sampling.cpp), [history tests](../tests/test_tui_history.cpp) and a [live terminal test](../tests/tui_cli.py) cover recovery, stale readings, navigation during discovery and quit. An active driver call can still delay shutdown. |
| Device order, optional NVML readings and Xe state | [Inventory tests](../tests/test_gpu_compute.cpp) cover reordered, partially visible and ambiguous adapters. [NVML fixtures](../tests/test_nvml_driver.cpp) and [Intel tests](../tests/test_intel_telemetry.cpp) exercise separate counters. [Windows tests](../tests/test_windows_adapter.cpp) keep adapter memory separate from process budgets. |
| Benchmark ownership and the core library | A shared catalog feeds the UI and report. [Benchmark tests](../tests/test_benchmarks.cpp) cover stopping between calls, throwing probes and partial results. [Core link tests](../tests/test_core_api.cpp) also run in the [core-only build](../CMakePresets.json). |
| Probe isolation, changing files and runtime loading | [Linux subprocess tests](../tests/test_subprocess.cpp) exercise deadlines and cleanup. [Hotplug tests](../tests/test_amd_telemetry.cpp) cover unreadable sensor files. [Runtime fixtures](../tests/test_ort.cpp) cover concurrent ONNX initialization. |
| Process controls, rescanning and PID reuse | [Processes tests](../tests/test_processes.cpp) check the displayed bindings, sorting, selection and PID reuse. [Process enrichment tests](../tests/test_amd_telemetry.cpp) check the shared join and per-device values. |
| Settings, counter rollback, disk selection and snapshot streams | [Configuration tests](../tests/test_config.cpp) include failed writes. [Counter tests](../tests/test_bandwidth.cpp) and [snapshot CLI checks](../tests/snapshot_cli.py) cover missing intervals, disk selection, JSON lines and output failures. |
| Windows staging and release recovery | The [portable package script](../packaging/windows/stage-portable.ps1) uses CMake install. [Archive checks](../packaging/windows/test-portable.ps1) run on extracted files. [Offline release tests](../packaging/test_release.py) cover failed and repeated uploads. |

The feature ideas and alternative designs in the original review remain proposals.

---

## Scope

This review covers the current working tree, including the local Intel telemetry and TUI changes that were not committed at the time of review. It focuses on correctness, stability, performance, architecture, test coverage, packaging, and terminal UI behavior.

The most important conclusion is that AI-Z does not need a large rewrite. The highest-risk problems can be addressed with three small structural changes:

1. Make the UI thread the sole owner of mutable TUI state.
2. Identify GPUs by stable hardware identity instead of backend-local array indexes.
3. Give samplers and benchmark workers explicit ownership, cancellation, and error boundaries.

## Prioritized Findings

### Critical: TUI state has cross-thread data races

The FTXUI renderer reads and resizes timelines while the update thread writes those timelines, clears GPU vectors, replaces process rows, and reads configuration. The plain `running` flag and portions of benchmark state are also shared across threads.

Relevant code:

- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L646-L681)
- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L775-L925)
- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L1055-L1063)

This can cause inconsistent frames, invalidated vector storage, memory corruption, or crashes. The renderer calling `ensureTimelineCapacity()` concurrently with `Timeline::push()` is particularly dangerous.

Recommended fix:

- Make the FTXUI thread the sole owner of `TuiState` and `Config`.
- Let the sampling thread construct a complete `TelemetryFrame` privately.
- Publish the frame through a mutex-protected single-slot mailbox.
- Post a custom FTXUI event and apply the frame on the UI thread.
- Use `std::atomic`, `std::jthread`, or a stop token only for worker control.

### High: Mixed-vendor GPU enumeration is incorrect

When NVML reports at least one NVIDIA GPU, `gpuCount()` returns only the NVML count. Intel and AMD devices are omitted. Sampling also treats the same integer as an NVML index or Linux sysfs index, even though those enumerations may use different orders.

Relevant code:

- [`src/aiz/metrics/gpu_sampler.cpp`](../src/aiz/metrics/gpu_sampler.cpp#L13-L68)
- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L514-L527)

This affects telemetry, snapshots, process attribution, and benchmarks on mixed-vendor systems. A transient NVML failure can also make an index refer to a different physical device through fallback code.

Recommended fix:

- Build one `GpuInventory` keyed by PCI BDF on Linux and LUID or PCI location on Windows.
- Store optional backend-local identifiers for NVML, ROCm, Level Zero, IGCL, ADLX, CUDA, Vulkan, and OpenCL.
- Deduplicate devices by stable identity.
- Dispatch telemetry and benchmarks through the inventory rather than a global ordinal.

### High: Benchmark worker ownership is unsafe

The update thread can join `benchThread` while the UI thread inspects, joins, or replaces the same `std::thread` object. Operations on one `std::thread` object are not safe from multiple threads.

Relevant code:

- [`src/aiz/tui/ncurses_bench.cpp`](../src/aiz/tui/ncurses_bench.cpp#L18-L21)
- [`src/aiz/tui/ncurses_bench.cpp`](../src/aiz/tui/ncurses_bench.cpp#L120-L211)
- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L740-L790)

Recommended fix:

- Keep the worker handle exclusively owned by the UI thread.
- Have the worker publish progress and completion messages.
- Join or replace the worker only in the UI event handler.
- Add cooperative cancellation between benchmark iterations.

### High: Shutdown can block indefinitely

Quitting waits for the update thread, GPU sampler, boot probe, and active benchmark. Some work uses fixed sleeps, unbounded `pclose()`, driver calls, or benchmark loops without cancellation.

Relevant code:

- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L1062-L1077)
- [`src/aiz/tui/ncurses_bootprobe.cpp`](../src/aiz/tui/ncurses_bootprobe.cpp#L24-L47)
- [`src/aiz/tui/ncurses_bench.cpp`](../src/aiz/tui/ncurses_bench.cpp#L207-L211)

Recommended fix:

- Use interruptible condition-variable waits instead of `sleep_for()` in workers.
- Pass a stop token into benchmarks and probes.
- Give subprocesses a timeout and terminate them during shutdown.
- Restore the terminal before waiting on optional background cleanup where possible.

### High: NVML polling forks from a multithreaded process

The Linux NVML timeout wrapper calls `fork()` after application threads are active. The child then runs C++, allocates memory, and invokes driver code before `_exit()`.

Relevant code:

- [`src/aiz/metrics/nvidia_nvml.cpp`](../src/aiz/metrics/nvidia_nvml.cpp#L84-L139)
- [`src/aiz/tui/ncurses_sampler.cpp`](../src/aiz/tui/ncurses_sampler.cpp#L183-L232)

After a multithreaded `fork()`, inherited libc or driver locks may remain permanently locked in the child. Serial per-field timeout calls can also make a nominal 500 ms sampling cycle take several seconds.

Recommended fix:

- Prefer one persistent helper process started before application worker threads.
- Load NVML and batch all device queries inside that helper.
- Communicate through a small versioned IPC message.
- Cache static data such as names, capabilities, and PCI mappings.

### High: Transient filesystem failures can terminate the application

Some filesystem iteration and entry inspection uses throwing overloads inside the telemetry worker. If an exception escapes a `std::thread` entry point, the process calls `std::terminate`.

Relevant code:

- [`src/aiz/tui/ncurses_telemetry.cpp`](https://github.com/ai-z/ai-z/blob/abb3914781e7e33e979268f89e4570d9b38b43b6/src/aiz/tui/ncurses_telemetry.cpp#L766-L772)
- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L775-L893)

CPU hotplug, hwmon removal, permission changes, or transient sysfs errors should make one metric unavailable, not terminate the TUI.

Recommended fix:

- Use `std::error_code` filesystem overloads and explicit iterator advancement.
- Add an exception boundary around each worker iteration.
- Preserve the previous valid sample and expose a short backend error status.

### High: NVML treats optional metrics as mandatory

The main NVML read returns no telemetry if power, temperature, or P-state fails, even when utilization and memory succeeded. The independent link query can then mark the result as present and prevent sysfs fallback.

Relevant code:

- [`src/aiz/metrics/nvidia_nvml.cpp`](../src/aiz/metrics/nvidia_nvml.cpp#L500-L535)
- [`src/aiz/tui/ncurses_telemetry.cpp`](https://github.com/ai-z/ai-z/blob/abb3914781e7e33e979268f89e4570d9b38b43b6/src/aiz/tui/ncurses_telemetry.cpp#L811-L835)

Recommended fix:

- Treat every telemetry field as independently optional.
- Merge NVML, sysfs, and platform fallback values field by field.
- Record a source per field internally when diagnostics are enabled.
- Do not let successful PCIe metadata suppress fallback for utilization or memory.

### High: Advertised controls do not match actual bindings

The Processes screen advertises number keys and `G`, while the event mapper uses `N/C/G/M/V` and `O`. Global `C` navigation is evaluated before the Processes CPU-sort binding, making CPU sort unreachable through `C`. The man page also advertises different F5/F6 behavior.

Relevant code:

- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L344-L469)
- [`src/aiz/tui/tui_core.cpp`](../src/aiz/tui/tui_core.cpp#L1671-L1712)
- [`docs/ai-z.1`](ai-z.1#L49-L65)

Recommended fix:

- Evaluate screen-local bindings before global letter shortcuts.
- Define bindings in one table.
- Generate footer labels, Help content, and manual documentation from that table where practical.
- Add table-driven tests for every visible shortcut.

### Medium: Configuration parsing and saving are fragile

User-controlled numeric fields are parsed with throwing `std::stoul`. Saving truncates the live configuration file directly and does not verify all write operations.

Relevant code:

- [`src/aiz/config/config.cpp`](../src/aiz/config/config.cpp#L178-L198)

A malformed or overflowing value can terminate startup. A disk-full or interrupted save can leave an empty or partial configuration.

Recommended fix:

- Parse with `std::from_chars`.
- Retain the current/default value on invalid input.
- Clamp refresh interval, sample count, and peak window to documented limits.
- Write to a sibling temporary file, flush and close it, then atomically rename it.

### Medium: Intel Xe utilization state is unstable and unsynchronized

Xe GT idle counters are appended in filesystem iteration order and compared later by vector position. Previous samples are kept in an unguarded static map.

Relevant code:

- [`src/aiz/metrics/linux_gpu_sysfs.cpp`](../src/aiz/metrics/linux_gpu_sysfs.cpp#L202-L248)

Directory reorder, counter rollback, GT disappearance, or concurrent callers can yield false 0%/100% readings or corrupt shared state.

Recommended fix:

- Key each counter by its tile/GT path.
- Reset an individual baseline when the counter decreases or disappears.
- Move previous samples into an owned collector object.
- Protect access if the collector remains callable by multiple threads.

### Medium: ONNX Runtime loading is not thread-safe

The global loader mutates its library handle and API pointer without synchronization. Concurrent first use can replace the handle while another caller uses a pointer from it. Stderr suppression also changes process-global state.

Relevant code:

- [`src/aiz/dyn/onnxruntime.cpp`](../src/aiz/dyn/onnxruntime.cpp#L155-L233)

Recommended fix:

- Initialize through `std::call_once` or an explicit mutex.
- Construct the library handle and API table locally.
- Publish one immutable result and keep the library loaded for process lifetime.
- Return initialization diagnostics without process-wide stderr redirection where possible.

### Medium: Snapshot-loop CLI and stream behavior are inconsistent

`--snapshot-loop=10` is accepted by the generic value parser but is not recognized by the exact-match loop-mode check, so it emits one snapshot and exits. A real loop always writes terminal-clear escape sequences, including when stdout is redirected.

Relevant code:

- [`src/aiz/app.cpp`](../src/aiz/app.cpp#L88-L151)
- [`src/aiz/snapshot/snapshot.cpp`](../src/aiz/snapshot/snapshot.cpp#L304-L348)

Recommended fix:

- Parse option presence and value in one operation.
- Accept both `--snapshot-loop 500` and `--snapshot-loop=500`.
- Clear the screen only when stdout is a TTY.
- Emit newline-delimited JSON when redirected.
- Restore previous signal handlers when the loop exits.

### Medium: Counter rollback and PID reuse can create false spikes

CPU, disk, network, and process collectors subtract unsigned counters without consistently checking rollback. Process history is keyed only by PID.

Relevant code:

- [`src/aiz/metrics/cpu_usage.cpp`](../src/aiz/metrics/cpu_usage.cpp#L21-L30)
- [`src/aiz/metrics/disk_bandwidth.cpp`](../src/aiz/metrics/disk_bandwidth.cpp#L40-L49)
- [`src/aiz/metrics/network_bandwidth.cpp`](../src/aiz/metrics/network_bandwidth.cpp#L27-L36)
- [`src/aiz/metrics/process_list.cpp`](../src/aiz/metrics/process_list.cpp#L28-L51)

Recommended fix:

- Rewarm a collector whenever a current counter is lower than its previous value.
- Key process samples by PID plus process start time.
- Clamp only after validating the source delta; do not use clamping to hide wraparound.

### Medium: Linux disk classification is based on device-name heuristics

Most names ending in a digit are treated as partitions. This drops valid whole devices such as `mmcblk0`, `md0`, and `dm-0`. A prefix filter such as `sda` can include both `sda` and its partitions.

Relevant code:

- [`src/aiz/platform/linux/metrics/disk_linux.cpp`](../src/aiz/platform/linux/metrics/disk_linux.cpp#L20-L33)

Recommended fix:

- Detect partitions through `/sys/class/block/<name>/partition`.
- Make an explicit device filter exact by default.
- If prefix filtering is needed, expose it as a separate option.

### Medium: Process enrichment repeats full process scans

`readProcessIdentity(pid)` enumerates all user processes to locate one PID. The TUI can call it once for every GPU process missing from the CPU top list.

Relevant code:

- [`src/aiz/metrics/process_list.cpp`](../src/aiz/metrics/process_list.cpp#L8-L21)
- [`src/aiz/tui/ftxui_ui.cpp`](../src/aiz/tui/ftxui_ui.cpp#L963-L978)

Recommended fix:

- Capture one process snapshot per refresh.
- Build a PID-to-identity map once.
- Merge CPU and GPU process data against that map.

### Medium: The core-library boundary is incomplete

`aiz-core` contains `app.cpp`, whose `App::run()` calls the CLI-only `makeUi()`. The resulting static archive has an unresolved dependency on `aiz::makeUi()`. Tests avoid this by compiling a small duplicate subset of production sources rather than linking the actual core library.

Relevant code:

- [`CMakeLists.txt`](../CMakeLists.txt#L101-L130)
- [`src/aiz/app.cpp`](../src/aiz/app.cpp#L266-L273)
- [`tests/CMakeLists.txt`](../tests/CMakeLists.txt#L67-L85)

Recommended fix:

- Move `app.cpp` and argument parsing into the CLI target.
- Keep `aiz-core` limited to reusable hardware, telemetry, snapshot, and benchmark services.
- Link tests against `aiz-core` instead of compiling source copies.
- Add install/export rules only if a public C++ SDK is intended.

### Medium: Windows release staging bypasses CMake install rules

CMake install rules stage optional runtime DLLs, but the release workflow copies only the executable, README, and license into the portable package.

Relevant code:

- [`CMakeLists.txt`](../CMakeLists.txt#L498-L548)
- [`.github/workflows/release.yml`](../.github/workflows/release.yml#L55-L70)

Recommended fix:

- Run `cmake --install` into a staging prefix.
- Add README and license to that staging directory.
- Build the ZIP and installer from the same staged tree.
- Add a clean-Windows package smoke test.

## Simple Architecture Improvements

### 1. Stable GPU inventory

Create a small `GpuInventory` service. Each record should contain:

- Stable identity: PCI BDF on Linux, adapter LUID or PCI location on Windows.
- Display name and vendor.
- Optional backend identifiers.
- Static capabilities.
- Availability diagnostics.

Telemetry, snapshots, process attribution, and benchmarks should consume these records. This removes mixed-vendor omission and backend-index ambiguity without introducing a large abstraction hierarchy.

### 2. Immutable telemetry frames

Collectors should produce a typed frame containing the latest CPU, memory, disk, network, GPU, and process values. The UI consumes a complete frame rather than sharing every timeline and vector with workers.

The UI remains responsible for:

- Screen and selection state.
- Timeline history.
- Rendering configuration.
- Applying worker progress messages.

Workers remain responsible for:

- Reading operating-system and vendor APIs.
- Constructing one complete sample.
- Reporting errors without mutating presentation state.

### 3. Stateful collectors

Replace static previous-sample maps with small collector instances. Each collector owns its baseline, retry policy, and device identity. This makes counter reset behavior testable and avoids hidden process-global synchronization.

### 4. One benchmark catalog

Define benchmark metadata once:

- Stable device identity.
- Backend.
- Workload and unit.
- Availability and reason.
- Runner factory.

Use the same catalog for the TUI and HTML report. This avoids duplicated row construction and incorrect cross-backend ordinal mapping.

### 5. Clear CLI/core separation

Keep argument parsing, terminal ownership, and report destinations in the executable. Keep typed telemetry and benchmark services in `aiz-core`. This makes the Python binding and tests exercise the same implementation as the CLI.

## Performance Improvements

These changes should improve performance without making the design complicated:

1. Batch vendor queries per sampling cycle instead of repeatedly initializing APIs or spawning one timeout child per field.
2. Cache static GPU names, PCI mappings, capabilities, and sensor paths. Invalidate on device loss or a low-frequency inventory refresh.
3. Capture the process table once per process-screen refresh and reuse it for CPU/GPU merging.
4. Avoid scanning Windows physical-drive indexes twice per frame; capture one disk counter snapshot and derive read/write rates from it.
5. Decouple the UI refresh rate from expensive vendor polling. The TUI can render at the requested cadence while GPU backends refresh at a safe backend-specific cadence.
6. Timestamp samples and calculate peak windows using elapsed time rather than assuming every refresh completed on schedule.

## UI Improvements

### Fixes

1. Add scrolling and selection auto-follow to Help, Hardware, Config, and Benchmarks. Hidden rows must not remain selectable without an overflow indicator.
2. Reconcile every visible shortcut with the event mapper and manual.
3. Add responsive width tiers:
   - Compact contextual footer below approximately 80 columns.
   - One-column Config layout on narrow terminals.
   - Reduced Processes columns on narrow terminals.
4. Show the active process sort and GPU-only filter with both color and a textual marker.
5. Use proper UTF-8 conversion and terminal display-width truncation instead of promoting individual UTF-8 bytes.
6. Make Hardware refresh invalidate or bypass the cache; the current refresh action can become a no-op after the first probe.

### Features

1. Add pause/resume and expose sampling cadence and history-window controls in a small status menu.
2. Add per-device GPU tabs on multi-GPU systems while retaining the aggregate overview.
3. Show why a metric is unavailable: unsupported, permission denied, backend missing, device reset, or transient failure.
4. Add benchmark progress, cancellation, and comparison with a previously saved result.
5. Add process search, pinning, and a per-process detail view.
6. Support clean NDJSON and CSV recording for telemetry sessions.
7. Add optional threshold alerts for temperature, utilization, memory pressure, and sustained PCIe traffic.
8. Respect `NO_COLOR` and ensure selected/active states do not rely on color alone.

## Test Strategy

The existing test target passes, but it compiles only dependency-light source files and does not exercise the primary runtime risks.

Highest-value additions:

1. ThreadSanitizer coverage for rendering while telemetry and benchmark progress are published.
2. Table-driven command mapping tests for every screen and documented key.
3. Frame or text snapshots at 120x32, 80x24, and 40x12, including UTF-8 device names.
4. Mixed NVIDIA/Intel/AMD inventory fixtures with different backend enumeration orders.
5. Backend fault injection for partial NVML fields, disappearing hwmon entries, and initialization retry.
6. Counter rollback, PID reuse, interface removal, and Xe GT reorder/reset fixtures.
7. CLI tests for both snapshot-loop argument forms and redirected NDJSON output.
8. Malformed, overflowing, and interrupted-save configuration tests.
9. CMake matrix builds with optional headers absent, CLI disabled, warnings enabled, and install staging enabled.
10. Windows portable-package and Python wheel/sdist smoke tests on clean environments.

Tests should link the production `aiz-core` target where possible. File and vendor API access can be injected through small reader interfaces or fixture paths; a broad mocking framework is unnecessary.

## Recommended Implementation Order

### Phase 1: Stability

1. Make TUI state UI-thread-owned.
2. Give benchmark and probe workers explicit ownership and cancellation.
3. Add worker exception boundaries and non-throwing filesystem access.
4. Fix command conflicts and align visible documentation.

### Phase 2: Device correctness

1. Introduce stable GPU inventory.
2. Merge telemetry field by field.
3. Bind benchmarks to stable device identities.
4. Make Xe and other previous-sample state collector-owned.

### Phase 3: Data and packaging quality

1. Harden configuration parsing and atomic saving.
2. Correct snapshot-loop parsing and redirected output.
3. Handle counter rollback and PID reuse.
4. Fix install staging and core/test target boundaries.

### Phase 4: UI and features

1. Add scrolling and responsive layouts.
2. Add metric availability diagnostics.
3. Add multi-GPU navigation and process improvements.
4. Add recording, alerts, and benchmark comparison.

## Validation Performed

- The existing test suite passed: 1/1 test executable.
- A clean warning-enabled build completed successfully.
- The warning build exposed ignored ONNX Runtime status values and substantial warning noise, especially in Vulkan initialization and unused TUI code.
- A build with OpenCL and Vulkan headers hidden correctly auto-disabled those backends and linked successfully.
- `--snapshot --snapshot-loop=10` produced one JSON object and exited, confirming the equals-form parsing defect.
- A redirected snapshot loop contained ANSI screen-clear sequences, confirming that it is not currently a clean machine-readable stream.
- The built `libaiz-core.a` contained an unresolved reference to `aiz::makeUi()`, confirming the CLI/core coupling.
- No production source files were changed as part of this review.