# CLI reference

On Windows 11 x64, `ai-z` opens the **experimental GUI**. On Windows, `ai-z dmon` streams GPU measurements and `ai-z benchmark` runs the benchmark suite in the terminal. The terminal dashboard and its keyboard shortcuts are for Linux.

The remaining dashboard, snapshot and configuration commands apply to Linux.

Run `ai-z` without arguments for the terminal interface. Press **F1** to see keyboard shortcuts alongside **Params**. In terminals narrower than 80 columns, press **Tab** to switch between the two lists. Use **↑**, **↓**, **Page Up** or **Page Down** to scroll.

From the command line, use `ai-z --help` to list the parameters for your installed build and `ai-z --version` to identify it.

## Dashboard commands

| Command | Behavior |
| --- | --- |
| `ai-z --debug` | Simulate timelines, processes and inference. Benchmarks still run on your machine. |
| `ai-z --view FILE` | Open a JSON layout without changing the saved selection. |
| `ai-z --check-view FILE` | Validate the layout and exit. Returns a nonzero status for invalid input. |
| `ai-z --lang zh-CN` | Select Simplified Chinese. Use `en` for English. |
| `ai-z --agent prompt` | Print the setup prompt for a [coding assistant](assistants.md). Other resources are `guide`, `paths`, `schema` and `defaults`. |

From a checkout, try the DMON preset.

```sh
ai-z --check-view examples/views/dmon.json
ai-z --debug --view examples/views/dmon.json
```

## GPU monitoring

`ai-z dmon` starts with a list of all GPU indices, model names and memory capacities where known. Each sample uses the index to identify the GPU. The first sample appears immediately, followed by one per second until **Ctrl+C**. CSV and `noheader` skip the GPU list.

```sh
ai-z dmon
ai-z dmon -i 0 -s pucmt -d 0.5 -c 10
ai-z dmon -o DT -s umt --csv > gpu.csv
```

Use `-i 0,2` to select GPU indices, `-d` for the interval in seconds and `-c` for the number of samples per GPU. The second example takes ten samples of GPU 0 at half-second intervals.

Combine metric groups with `-s`. The default is `puc`. Use `-s all` for every group.

| Group | Readings |
| --- | --- |
| `p` | Board power and GPU, memory and hotspot temperatures |
| `u` | GPU, memory controller (`mem`), encoder, decoder, video, SM and readable Intel DRM client activity |
| `c` | Memory and GPU clocks |
| `m` | Used and total VRAM in MiB and occupied capacity (`vram`) in percent |
| `t` | PCIe RX and TX in MiB/s and total in GB/s. A value of 1 in `est` marks estimated rates. |
| `e` | Correctable, uncorrectable and deferred ECC error counts |
| `v` | Throttling status (1 means active) |
| `f` | Fan speed in percent and RPM |
| `b` | Performance state or policy, power limit, average and instantaneous power in W, and cumulative energy in mJ |
| `r` | Cumulative time in ns under power and thermal limits, software and hardware thermal slowdown, and external power braking |
| `l` | Negotiated PCIe generation and lane count, PCIe replays since reset, and used and total BAR1 memory in MiB |
| `a` | JPEG and optical flow utilization in percent, and video clock in MHz |
| `h` | AMD firmware sample count and cycles under power and thermal limits |
| `x` | Graphics, SoC and memory voltages, regulator temperatures, SoC, fabric and DCLK clocks, CPU-visible VRAM and GTT, PCIe capacity, load and status |
| `i` | Intel engine and execution unit (EU) activity, memory and Xe Link bandwidth, package power and energy, burst and peak power limits, board and regulator temperatures, throttle reasons |
| `q` | Intel RAS errors, offline memory pages, ECC mode and device health. `_cor` means correctable and `_unc` means uncorrectable. Group `e` shows memory ECC counts. |

For Intel GPUs, try `ai-z dmon -s uciq -c 3 --csv`. AI-Z loads Level Zero Sysman at runtime. Linux also uses `xe` or `i915` sysfs and hwmon. Windows uses IGCL to match the adapter. Available counters depend on the driver, hardware and permissions. The first poll primes rate counters. A single snapshot or Python call takes a short extra sample when needed.

The `engsrc` column shows `device` for Sysman engine counters. When these counters are unavailable on Linux, `clients` covers only DRM clients that AI-Z can read through `/proc`. Work from other users or short-lived processes may be missing. Snapshots and Python mark this fallback with `+fdinfo` in `source`. The GPU utilization column stays independent. Group `u` reports the busiest class across these clients in `clients`.

Group `i` also shows free VRAM in MiB (`free`) and the maximum configurable card power limit in watts (`maxlim`). Group `q` reports cache and non-compute totals (`cache_tot`, `noncomp_tot`) when both error counts are available.

`memrd` and `memwr` use decimal MB/s. `membw` divides their sum by peak bandwidth and stays unavailable when the driver omits the peak. `vram` measures occupied capacity. `xerx` and `xetx` sum reporting Xe Link ports. `pkgpwr` and `pkgmj` cover the GPU package. Keep them separate from card power and energy. `reason` can combine multiple GPU clock limits, such as `PL1+thermal`.

For native Level Zero execution unit profiling on Linux, open **F4 → Sampling → Intel EU profiling**, press **Space** to enable it, then **S** to save and restart AI-Z. You can also set `intelEuProfiling=true` in `config.ini`. It defaults to off and applies to dashboards, `dmon` group `i` and snapshots.

An explicit `ZET_ENABLE_METRICS=0` or `ZET_ENABLE_METRICS=1` overrides the saved setting at startup. The driver must expose a compatible time-based metric group and grant access to GPU performance counters. A competing profiler may already hold them. See [Linux Xe permissions](gpus/intel.md#linux-xe-permissions) for a one-time test.

`euact`, `eustall` and `euidle` show the percentages of time execution units spend active, stalled and idle. AI-Z reads EU or XVE counters directly. It calculates idle time as 100% minus active and stalled time when the driver supplies only those two percentages. The first poll opens the stream. The `ai-z dmon` command prints `-` for missing readings.

On AMD Linux systems, try `ai-z dmon -s ubalhx -c 2 --csv`. The `pstate` column can show a policy such as `auto`. See the [AMD metric reference](gpus/amd.md#amd-metric-reference) for the units and meaning of groups `h` and `x`. If readings are missing, [check the driver and sensor access](gpus/amd.md#enable-more-readings).

On Windows, builds with ADLX support can report AMD fan RPM, voltage, hotspot and memory temperatures. Board power includes memory when the driver provides total board power.

On supported NVIDIA GPUs, use `ai-z dmon -s brlafv -c 2 --csv` to include fan speed and current throttling status alongside these counters. Subtract successive `energy` values for the same GPU and divide by 1000 to get joules. Discard intervals across a counter reset. The `thermal` policy counter can overlap with `swtherm` and `hwtherm`, so avoid adding them together. See the [NVIDIA metric reference](gpus/nvidia.md#nvidia-metric-reference) for units and [check SM activity](gpus/nvidia.md#enable-sm-activity) if `sm` stays blank.

A dash (`-`) means the reading is unavailable. Some rates need two samples. Use `-o D` for the local date, `-o T` for local time or `-o DT` for both. CSV includes units in the column names. Use `--format csv,nounit` for plain names or `--format csv,noheader` for data rows only. See `ai-z dmon --help` for all options.

## JSON snapshots

Write one sample to a file without opening the dashboard.

```sh
ai-z --snapshot > snapshot.json
```

The JSON object contains a UTC `timestamp` and a `devices` array. Select entries by `device_type`. Readings include unit strings and absent fields mean unavailable data. For GPUs, `vram_util` and the legacy `mem_util` describe occupied capacity. `memory_activity` describes memory controller activity.

AI-Z measures CPU, disk and network changes over a short interval before writing the first snapshot. Invalid intervals leave gaps. Disk and network rates and directional PCIe fields use MiB/s (1,048,576 bytes per second). Older builds labeled those values MB/s. The numbers and field names are unchanged.

On supported GPUs, `energy` is in mJ, throttling durations such as `power_cap_time` are in ns, and `bar1_used` and `bar1_total` are in bytes.

Intel snapshots include per-engine `engine_*` percentages, per-port `xe_link_port_*` rates in MB/s and `ras_*` integer counts. `memory_bandwidth_util` reports bandwidth saturation.

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

Use `ai-z --snapshot --snapshot-loop 1000` or `ai-z --snapshot --snapshot-loop=1000` to sample once per second until **Ctrl+C**. The default interval is 500 ms and the minimum is 10 ms. A terminal refreshes in place. Redirected output contains one JSON object per line, so you can write a log with `ai-z --snapshot --snapshot-loop 1000 > samples.jsonl`.

## Reports

- `ai-z --hardware` prints a hardware report and exits.
- `ai-z benchmark` runs all available [benchmarks](benchmarks.md#run-the-suite), prints the results table and exits.
- `ai-z --bench-report` runs the [benchmark suite](benchmarks.md) and prints the saved HTML path. To export only existing results, use **2** on the Benchmarks page.

## Windows diagnostics

Run `ai-z dmon -s uciq -c 3` to inspect GPU readings. On Windows 11, open **Hardware** in the experimental GUI for device and driver information.

## Configuration files

Run `ai-z --agent paths` to find the active config and views directory. On Linux the default is `~/.config/ai-z/`, or `$XDG_CONFIG_HOME/ai-z/` when set. Settings live in `config.ini` and imported layouts in `views/`. Restart AI-Z after external edits.
