# Linux desktop reference for Windows 11

These are screenshots of the experimental **Linux** app on Ubuntu 24.04 at 1440 × 884. Open a PNG at its original size to compare spacing, wrapping, charts and sidebar alignment. All images are in this folder so they work offline in a Windows checkout.

![Linux System Overview in dark mode](overview-dark.png)

| Key | Page | Dark | Light |
| --- | --- | --- | --- |
| 1 | System Overview | [Dark](overview-dark.png) | [Light](overview-light.png) |
| 2 | Timelines | [Dark](timelines-dark.png) | [Light](timelines-light.png) |
| 3 | DMON | [Dark](dmon-dark.png) | [Light](dmon-light.png) |
| 4 | Custom | [Dark](custom-dark.png) | [Light](custom-light.png) |
| 6 | LLM | [Dark](llm-dark.png) | [Light](llm-light.png) |
| 7 | Memory Map | [Dark](memory-dark.png) | [Light](memory-light.png) |
| F5 | Processes | [Dark](processes-dark.png) | [Light](processes-light.png) |
| F4 | Config | [Dark](config-dark.png) | [Light](config-light.png) |
| F1 | Help | [Dark](help-dark.png) | [Light](help-light.png) |
| F2 | Hardware | [Dark](hardware-dark.png) | [Light](hardware-light.png) |
| F3 | Benchmarks | [Dark](benchmarks-dark.png) | [Light](benchmarks-light.png) |

The captures use simulated telemetry. Hardware uses a sample inventory and Benchmarks shows an idle CPU example from a temporary capture build. The regular Linux app still probes real hardware for those pages in debug mode. The four demo GPUs and connected demo model illustrate the layout. Windows shows devices and servers available on your machine.

## Compare on Windows 11

1. Extract the portable ZIP from Windows CI in full and open `ai-z.exe`. For a local build, follow the [Windows build instructions](../../AGENTS.md#experimental-windows-11-desktop-app).
2. Start with System Overview. At full width look for GPU histories above CPU, RAM and disk on the left, with DMON and GPU processes on the right. Narrow the window until those columns stack. Check the chart colors in both themes using **Config** (F4).
3. Try Hardware (F2) at 100% and 150% display scaling. Long values should wrap within their own cards. Collapsing a section should leave other devices in the same columns.
4. Open **LLM** (6) or **Memory Map** (7). Use **Connect to server** with a trusted endpoint. **Test** leaves the active endpoint alone. **Save and Connect** persists it. Check pause, resume and disconnect. Server data varies by engine and available telemetry.
5. Check the Windows-specific GPU details, process controls, timeline inspection and benchmark reports separately. The Linux Config and Help screenshots include Linux-only settings and commands.

For automated captures from a local build, run the following PowerShell commands from the repository root. The interactive smoke test navigates the app, exercises controls and exits. Its captures contain real system data, so review them before sharing.

```powershell
$folder = New-Item -ItemType Directory -Force -Path .\build\windows-review
$env:AI_Z_GUI_TEST_OVERVIEW_SCREENSHOT = Join-Path $folder.FullName 'overview.png'
$env:AI_Z_GUI_TEST_HARDWARE_SCREENSHOT = Join-Path $folder.FullName 'hardware.png'
$env:AI_Z_GUI_TEST_LLM_SCREENSHOT = Join-Path $folder.FullName 'llm.png'
$env:AI_Z_GUI_TEST_MEMORY_MAP_SCREENSHOT = Join-Path $folder.FullName 'memory.png'
$test = Start-Process .\build\Release\gui\Aiz.Gui.exe -ArgumentList '--ui-smoke' -Wait -PassThru
$test.ExitCode
```
