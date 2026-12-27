# AI-Z Windows 11 GUI implementation plan

Make a native desktop app the primary way to use AI-Z interactively on Windows. Use Task Manager as the quality benchmark for responsiveness, trustworthy readings, keyboard navigation and display scaling. Give AI-Z its own layout centered on the questions it answers best: which device is doing the work, how much headroom it has, and how that affects inference or benchmark performance.

The experimental desktop app includes Overview, Performance, Processes, Inference, Hardware and Benchmarks. The portable distribution contains `gui\Aiz.Gui.exe` and the command-line `ai-z.exe`. See the [contributor guide](AGENTS.md) for build and smoke-test commands.

## Windows preview update

- **Benchmarks.** The page opens the latest saved run, shows the active device and test during a run, and compares matching measurements across adapters. A device selector groups compute and memory results. Timing notes are available under *Show details*. Unavailable and failed tests retain their reasons in an expandable list. The desktop test ran the suite, observed progress through the window and read the measured results through UI Automation.
- **Processes.** Column dividers support dragging and keyboard resizing. Sort headers expose direction, Ctrl+F focuses the filter, and *Open file location* selects the executable in Explorer. Tests checked header and row alignment with 1,000 live-updating rows, keyboard focus and the file selected in Explorer.
- **Performance.** The 60-second chart switches between utilization, dedicated GPU memory and board power. Pointer and arrow-key inspection show timestamps and values with the correct units. A desktop keyboard test switched between GiB and watts and inspected historical samples. Missing readings remain gaps.
- **Real inference.** A local llama.cpp server ran Qwen3-1.7B with 12 layers on the RX 6700S. Over five generations it decoded 26.7–28.8 tokens/s in one run. The GUI displayed the model and a live token rate. Median process CPU was 17.97% in both AI-Z and the independent Windows reading. Median GPU utilization was 10.93% in AI-Z and 11.01% in the Windows GPU counter. Working-set bytes matched. These comparisons used Windows counters. The running Task Manager window did not expose its numeric rows to automation.
- **Window lifecycle.** Minimization suspends native sampling after an in-flight read. Restoring wakes the worker, and closing the window joins it off the UI thread. On this PC, seven minimize/restore cycles followed by six minutes minimized left handle counts between 2,848 and 2,855. The test window closed in 189 ms. Process Snapshotting recorded events, files, sections and other handle types. The previous build also stayed stable on this repeat, so the cause of the earlier spike remains unconfirmed.
- **Distribution.** Windows build and release workflows test the finished ZIP. The fresh Windows runner extracts it and launches both programs before installer validation. A separate step is configured to exercise the UI with a Windows contrast theme and restore the prior setting. Explorer extracted all 555 files locally, their hashes matched the staged release, and the extracted app passed its UI smoke test. Moving the live window between both 96-DPI monitors, maximizing and restoring passed. A clean Windows 11 client, a Narrator listening check and a move between different monitor scale factors still require a suitable desktop.

## Initial verification

- Windows Release builds passed with both frontends enabled and with the CLI disabled. The native tests and GUI smoke test passed. The extracted zip also passed its interactive test with 1,000 process rows.
- Linux Release CTest, dashboard preset validation and two-round Windows `dmon` sampling passed. The Windows benchmark worker writes typed measurements for the GUI and an HTML report for sharing. The GUI can also import earlier HTML reports. English, Simplified Chinese and Japanese installation guide checks passed.
- The integrated Radeon and RX 6700S were selected independently. A Direct3D compute workload ran on each adapter, and the monitor sampled the workload PID. A loopback endpoint served inference counters and was then disconnected while local telemetry continued updating.
- On the visible Windows desktop, the final extracted app exposed its first accessible page in 1.23 seconds and its first memory reading in 1.94 seconds on one launch. At the default 500 ms refresh, the seven-minute run used 0.13–0.76% of system CPU after restore. Working set rose from 234 MiB to 264 MiB. An earlier foreground run timed out during shutdown. This repeat closed normally.
- The same portable build passed 61 window-response checks over 30 minutes on a separate Windows desktop and shut down cleanly. It spent roughly 23 minutes restored and seven minimized. Average system CPU use was 0.14%. From the 2½-minute mark to shutdown, working set increased from 226 to 240 MiB (+6.5%). Handle count was stable near 2,865 while restored, rose to 3,385 at minimization and finished at 3,436. Handle stability during extended minimized use remains open.
- Windows CI has a separate install, upgrade and uninstall job for the packaged zip. A clean Windows 11 client, mixed-DPI monitor moves, high-contrast mode and a Narrator listening check remain release qualification items.

## Stack and entry points

| Area | Decision |
| --- | --- |
| Windows UI | Use C# and WinUI 3 XAML on .NET 10 LTS. Pin a .NET 10 SDK for the GUI and start with Windows App SDK 2.7.2, the stable release verified in December 2026. Use standard window controls and system theme resources. |
| Charts | Draw timestamped samples with Win2D. Redraw when the data, size or pointer position changes. Provide a text equivalent for each chart. |
| Telemetry | Reuse the C++20 collectors through a small versioned C ABI in `ai-z-gui-core.dll`. Keep vendor libraries runtime-loaded. |
| Distribution | Publish an unpackaged, self-contained x64 folder. The Windows installer and Start menu launch `Aiz.Gui.exe`. |
| CLI and Linux | Bare `ai-z` launches the experimental GUI on Windows 11. Windows terminal commands are `ai-z dmon` and `ai-z benchmark`, with the same behavior as on Linux. Direct new Windows interactive UI work to the GUI. Continue supporting the Linux terminal dashboard. |

Platform references: [Windows App SDK releases](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/downloads/) and [.NET support policy](https://dotnet.microsoft.com/en-us/platform/support/policy).

## Milestone 1 — Deliver a live GPU Performance page

- [x] Add the WinUI project under `gui/win/` and an `AI_Z_BUILD_WIN_GUI` CMake option enabled by default for Windows x64 CLI builds. Make `ai-z-gui` depend on the native bridge and invoke the managed publish step once. Stage the bridge and its runtime dependencies in the publish folder. Validate a GUI-only build with `AI_Z_BUILD_CLI=OFF`. [Existing target definitions](CMakeLists.txt)
- [x] Extract the stateful GPU reader shared by the dashboard and `dmon` into a UI-independent native target. Preserve per-adapter counter baselines and exercise the existing callers after extraction. Add a worker that samples at a default 500 ms cadence. [GPU reader](src/aiz/metrics/gpu_reader.h) · [Dashboard sampling loop](src/aiz/tui/ftxui_ui.cpp)
- [x] Give the bridge engine creation, latest-snapshot retrieval and shutdown operations. Specify buffer ownership, ABI version, units, timestamps, adapter identity and field availability. Publish completed snapshots with increasing generation numbers. Keep at most one pending UI update so the window can catch up after a resize or stall.
- [x] Open the window before probing hardware. Build a device selector, CPU and RAM summaries, and a 60-second GPU utilization chart. Identify Windows adapters by LUID within the session. Show unavailable values as an em dash and leave gaps for missing samples. Slow collection and suspend chart redraws while minimized.

**Acceptance check.** Unzip the published folder on a clean Windows 11 x64 system and launch it as a standard user. On a multi-GPU machine, apply load to one adapter at a time and verify the matching graph moves. Resize, snap, minimize and restore the window during collection. Simulate a delayed sensor and verify that navigation still responds. Record time to first frame, time to first valid reading, CPU use and working set for both visible and minimized states. Use these measurements to set performance budgets for the release build.

## Milestone 2 — Make the live Processes table dependable

- [x] Add a full Windows process inventory for the GUI. The current collector filters by user, skips processes it cannot open, and stores the executable path in `cmdline`. Retain enumerable rows when individual readings are inaccessible. Return executable path, working set and creation time as distinct fields. Preserve the existing top-process API for its callers. [Windows enumeration](src/aiz/platform/windows/process_windows.cpp) · [Top-process sampling](src/aiz/metrics/process_list.cpp)
- [x] Track CPU deltas and row identity by PID and creation time. Reset baselines on PID reuse. Build a virtualized, searchable table with name, PID, CPU and working set. Share column widths across header and rows, sort by raw values with a stable tie-breaker, and apply changes in one UI batch.
- [x] Add per-process GPU utilization and memory after validating attribution across adapters. If using `GetProcessIoCounters`, label the resulting rates **I/O read** and **I/O write**. Ship per-process network throughput separately if a reliable source is added. [Windows I/O counter definitions](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-io_counters)
- [x] Deliver read-only monitoring first. Add End Task once PID reuse, process exit and access denial have tests. On confirmation, verify creation time and perform the action using the same process handle.

**Acceptance check.** Replay 1,000 synthetic process rows at 200 ms intervals while filtering, scrolling and sorting by CPU. Check that focus and selection follow the same process across updates and that scrolling remains usable. On real hardware, exercise process churn and restricted rows. Compare CPU, working set and GPU readings against reference counters with matching definitions and sampling windows.

## Milestone 3 — Expose AI-Z's hardware and inference features

- [x] Extend Performance with available engine utilization, dedicated and shared GPU memory, temperature, power and PCIe throughput. Label units and show the sample time when the last reading is stale. Add an Overview that links each device summary to its detail page.
- [x] Add inference endpoint status, token throughput and available latency metrics. Poll endpoints independently so a timeout cannot delay local hardware sampling. Make the existing inference library available to CLI and GUI builds independently. [Inference target](CMakeLists.txt)
- [x] Add a hardware details page and a Windows view of benchmark results. Cache static device and driver information separately from live readings. Keep graph history bounded by elapsed time when the user changes the refresh rate.

**Acceptance check.** Run an inference workload and use the GUI to identify its GPU, inspect memory and power over the same interval, and review throughput. Disconnect the endpoint and verify local charts continue updating. Check the UI with a missing sensor, an idle GPU and multiple adapters.

## Milestone 4 — Package and qualify the Windows release

- [x] Stage the self-contained GUI in Windows CI and produce a portable zip. Update Start menu and desktop shortcuts and the post-install launch action to open the GUI directly. The installer CI job checks install, upgrade, shortcut replacement, launch and uninstall on a separate runner. [Windows CI](.github/workflows/ci-windows.yml) · [Installer entry points](packaging/windows/ai-z.iss)
- [x] Run native CTest and managed tests for bridge layout and lifetime, snapshot generations, missing values and process identity. Add a staged-folder smoke check. Test the actual window in an interactive desktop session.
- [x] Exercise light and dark theme changes, keyboard focus, process selection and accessible chart summaries in the running app.
- [ ] Complete a high-contrast and Narrator walkthrough, then move the window between monitors at different DPI settings while the table and charts update.
- [x] Localize the GUI's initial English and Simplified Chinese strings. Update contributor build instructions and the published installation guide, including its Simplified Chinese and Japanese translations.

**Release gate.** Run the packaged build for 30 minutes on representative Windows 11 hardware. Compare launch time, CPU overhead, working set after warm-up and UI responsiveness with the budgets established in milestone 1. Check that handles and memory settle after repeated page changes. Verify the installed shortcuts open the GUI, existing CLI commands produce their expected output, and the Linux build and tests pass.
