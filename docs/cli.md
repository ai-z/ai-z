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

From a checkout, try the GPU Fleet preset.

```sh
ai-z --check-view examples/views/gpu-fleet.json
ai-z --debug --view examples/views/gpu-fleet.json
```

## JSON snapshots

Write one sample to a file without opening the dashboard.

```sh
ai-z --snapshot > snapshot.json
```

The JSON object contains a UTC `timestamp` and a `devices` array. Select entries by `device_type`. Readings include unit strings and absent fields mean unavailable data. For GPUs, `vram_util` and the legacy `mem_util` describe occupied capacity. `memory_activity` describes memory controller activity.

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
