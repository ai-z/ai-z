# CLI reference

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
| `u` | GPU, memory controller (`mem`), encoder, decoder, video and SM activity |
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

On AMD Linux systems, try `ai-z dmon -s ubalhx -c 2 --csv`. The `pstate` column can show a policy such as `auto`. For the units and interpretation of `h` and `x`, see [AMD GPUs on Linux](amd-linux.md).

On Windows, builds with ADLX support can report AMD fan RPM, voltage, hotspot and memory temperatures. Board power includes memory when the driver provides total board power.

On supported NVIDIA GPUs, use `ai-z dmon -s brlafv -c 2 --csv` to include fan speed and current throttling status alongside these counters. Subtract successive `energy` values for the same GPU and divide by 1000 to get joules. Discard intervals across a counter reset. The `thermal` policy counter can overlap with `swtherm` and `hwtherm`, so avoid adding them together.

A dash (`-`) means the reading is unavailable. Some rates need two samples. Use `-o D` for the local date, `-o T` for local time or `-o DT` for both. CSV includes units in the column names. Use `--format csv,nounit` for plain names or `--format csv,noheader` for data rows only. See `ai-z dmon --help` for all options.

## JSON snapshots

Write one sample to a file without opening the dashboard.

```sh
ai-z --snapshot > snapshot.json
```

The JSON object contains a UTC `timestamp` and a `devices` array. Select entries by `device_type`. Readings include unit strings and absent fields mean unavailable data. For GPUs, `vram_util` and the legacy `mem_util` describe occupied capacity. `memory_activity` describes memory controller activity.

On supported GPUs, `energy` is in mJ, throttling durations such as `power_cap_time` are in ns, and `bar1_used` and `bar1_total` are in bytes.

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

Use `ai-z --snapshot --snapshot-loop 1000` to refresh the display once per second until **Ctrl+C**. The interval defaults to 500 ms. This mode clears the terminal between samples. For machine-readable logs, use individual snapshots or the [Python sampler](python.md#log-a-short-run).

## Reports

- `ai-z --hardware` prints a hardware report and exits.
- `ai-z --benchmark` runs all available [benchmarks](benchmarks.md#run-the-suite), prints the results table and exits.
- `ai-z --bench-report` runs the [benchmark suite](benchmarks.md) and prints the saved HTML path. To export only existing results, use **2** on the Benchmarks page.

## Windows diagnostics

Run the command that matches the missing reading. Use `.\ai-z.exe` in a portable installation.

| Option | Diagnostic |
| --- | --- |
| `--diag-pcie` | PCIe link details |
| `--diag-adlx` | AMD ADLX |
| `--diag-igcl`, `--diag-igcl-full` | Intel Graphics Control Library |
| `--diag-d3dkmt` | D3DKMT VRAM |
| `--diag-pdh-gpu` | Windows GPU memory counters |

## Configuration files

Run `ai-z --agent paths` to find the active config and views directory. On Linux the default is `~/.config/ai-z/`, or `$XDG_CONFIG_HOME/ai-z/` when set. Settings live in `config.ini` and imported layouts in `views/`. Restart AI-Z after external edits.
