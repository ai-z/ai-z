# AI-Z documentation

On Windows 11 x64, `ai-z` opens the **experimental GUI**. On Windows, `ai-z dmon` streams GPU measurements and `ai-z benchmark` runs the benchmark suite in the terminal. The terminal dashboard and its keyboard shortcuts are for Linux.

## Quick start

On Linux, run `ai-z --version` to check your installed version. The docs open on the latest release. Use the version menu at the top of the page to select a specific release or `master` for the latest changes.

[Install AI-Z](installation.md) and run `ai-z` in a terminal to see your machine. On Linux, to explore the dashboards without a running model, use the built-in demo.

```sh
ai-z --debug
```

Press **2** for Timelines, **3** for DMON or **F5** for Processes. Press **1** on a dashboard to return to System Overview. Use **F1** for help and **Q** to quit.

## Monitor a workload

Start a model and watch the generation rate alongside GPU activity in [Timelines](monitoring.md). If VRAM fills up, open [Processes](processes.md) to find the PID that owns the allocation. Check the device and driver in [Hardware](hardware.md).

Press **3** for [DMON](custom-views/index.md#preview-and-import), a live table of GPU samples. Press **4** to choose H. Bars or an installed dashboard and get example prompts for creating your own.

## Run benchmarks

Press **F3** to [compare GPU backends](benchmarks.md), test CPU memory bandwidth or measure transfers between the host and a GPU. [Under the hood](methodology.md) explains how AI-Z counts operations, times transfers and checks results.

## Connect a coding assistant

Open **Config** with **F4**, then press **P**. Paste the prompt into Claude Code, Codex or Copilot and ask for a custom dashboard or a summary of local readings. [Follow the assistant guide](assistants.md) for examples and a read-only first task.

## Use the Python API

The [Linux Python package](python.md) exposes the C++ collectors directly. Log numeric readings next to training steps or inference timings. See the [API reference](python-api.md) for fields and units.

```python
import aiz

for gpu in aiz.sample_all_gpus():
    print(gpu.name, gpu.vram_used_gib, gpu.vram_total_gib)
```
