# AI-Z Python library

Sample CPU, memory, GPU, disk and network activity from a Linux Python process. AI-Z calls the same C++ collectors as the terminal app. GPU support includes NVIDIA NVML, AMD SMI, ROCm SMI, Intel Level Zero and Linux DRM/sysfs, depending on the installed drivers.

## Installation

The 0.5.1 wheel builds target Linux x86-64 and CPython 3.9–3.14. Install `ai-z` and import `aiz`.

```sh
python -m pip install --upgrade ai-z
```

Since 0.4.0 the [standalone app](https://www.ai-z.org/docs/installation/) is installed separately. When working from a source checkout, run `python -m pip install ./python` at the repository root with a C++20 toolchain.

## Collect a sample

```python
import json
import time
import aiz

metrics = aiz.Metrics(gpu_sampler=aiz.GpuSampler())
metrics.prime()
time.sleep(0.5)
sample = metrics.sample()
ram = sample["ram"]
if ram is not None:
    print(f"RAM {ram.used_gib:.1f} / {ram.total_gib:.1f} GiB")

for gpu in sample["gpus"]:
    print(gpu.index, gpu.name, gpu.pci_slot_name, gpu.source)
    if gpu.util_pct is not None:
        print(f"GPU busy {gpu.util_pct:.1f}%")

print(json.dumps(aiz.to_dict(sample), allow_nan=False))
```

Call `prime()` and `sample()` on the same thread. CPU utilization and I/O rates return `None` until a baseline is available. Zero is a valid measurement. Disk, network and directional PCIe rates use MiB/s and retain the existing `_mbps` names. You can also call individual functions such as `aiz.sample_ram()`, `aiz.sample_gpu(0)` and `aiz.sample_all_gpus()`.

## Stream GPU counters

```python
import aiz

for devices in aiz.dmon(interval=0.5, count=4):
    for gpu in devices:
        print(gpu.index, gpu.power_watts, gpu.vram_util_pct, gpu.pcie_load_pct)
```

The first poll is immediate. The sampler retains per-device baselines across polls. Counter availability depends on hardware, drivers and permissions.

## Run benchmarks

The development version includes native CPU and GPU benchmarks. Install it with `python -m pip install ./python` from the repository root. The standalone CLI is optional.

```python
import json
import aiz

for test in aiz.list_benchmarks(device="gpu", metrics=["fp32"]):
    print(test["device"], test["backend"], test["error"] or "ready")

results = aiz.benchmark(device="cpu", metrics=["memory"])
print(json.dumps(results, indent=2, allow_nan=False))
```

Both functions default to the `basic` category. Select `inference`, `memory`, `projections`, `streaming`, `attention` or `blocks` with `category`. Use `aiz.list_benchmarks(category="projections")` to discover metric keys. For a projection sweep, `value` gives single-row GFLOPS and `summary` includes the other row counts.

```python
import aiz

for row in aiz.benchmark(category="projections", gpu=0, metrics=["ffn_up_q4_k"]):
    print(row["backend"], row["summary"] if row["success"] else row["error"])
```

Narrow a category with `device`, `gpu`, `backend` and `metrics` filters. For example, `aiz.benchmark(gpu=0, backend="hip", metrics=["fp32"])` selects FP32 on GPU 0 through ROCm. Check each result’s `success` and `error` before using `value` and `unit`. Pass `progress=print` for updates or `report_path="results.html"` to create a new report.

## Explore the API

- `aiz.snapshot()` takes a JSON-compatible sample. `aiz.to_dict(sample)` exports an existing reading without polling again.
- `aiz.sample_cpu_cores()` returns percentages by logical CPU. `aiz.sample_cpu_temperatures()` returns available package temperatures.
- `aiz.probe_hardware()` reports CPU instructions and GPU, network, disk and NPU details.
- `aiz.ProcessSampler()` tracks the current user's processes with per-GPU usage where available.
- `aiz.InferenceSampler()` parses server metrics and llama.cpp slot responses supplied by your application.

See the [Python guide](https://www.ai-z.org/docs/python/) and [API reference](https://www.ai-z.org/docs/python-api/) for examples and units. The package includes type hints for the native extension.

## License

MIT. See the license files in the package.
