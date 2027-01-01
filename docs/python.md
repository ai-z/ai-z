# Python guide

Use `aiz` to sample hardware from a Python process on Linux. The package calls the same C++ collectors as the terminal app through native bindings. You can use it without running AI-Z in a second terminal.

## Install the library

The [PyPI package](https://pypi.org/project/ai-z/) is named **ai-z**. Import it as **aiz**. The 0.5.1 wheel builds target CPython 3.9 through 3.14 on Linux x86-64. For an unreleased checkout, run `python -m pip install ./python` from the repository root with a C++20 toolchain.

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade ai-z
python -c "import aiz; print(aiz.__version__)"
```

If you used the command installed by the older 0.3.1 package, install the [standalone app](installation.md) separately before upgrading to keep using the terminal dashboards.

## Take your first sample

CPU utilization and I/O rates need two observations. Prime the collectors once, allow some work to happen and take a sample on the same thread.

```python
import time
import aiz

metrics = aiz.Metrics()
metrics.prime()
time.sleep(0.5)
sample = metrics.sample()

cpu = sample["cpu_pct"]
ram = sample["ram"]
if cpu is not None:
    print(f"CPU  {cpu:.1f}%")
if ram is not None:
    print(f"RAM  {ram.used_gib:.1f} / {ram.total_gib:.1f} GiB")
```

Without a baseline, CPU utilization and disk and network rates return `None`. A counter reset can also leave a gap. Zero means AI-Z measured no activity. Test for `None` explicitly before formatting.

In 0.5.1, use `aiz.to_dict(sample)` to export the reading above without advancing the collectors. To collect a fresh reading for JSON, call `aiz.snapshot()`.

```python
import json
import aiz

print(json.dumps(aiz.snapshot(), allow_nan=False))
```

## Inspect every GPU

```python
import aiz

for gpu in aiz.sample_all_gpus():
    print(f"GPU {gpu.index}  {gpu.name}  ({gpu.source})")
    if gpu.util_pct is not None:
        print(f"  Busy  {gpu.util_pct:.1f}%")
    if gpu.vram_used_gib is not None:
        print(f"  VRAM  {gpu.vram_used_gib:.2f} GiB")
    if gpu.power_watts is not None:
        print(f"  Power {gpu.power_watts:.1f} W")
```

The loop also works on hosts with no visible GPU. If a device is missing, compare `aiz.enumerate_gpus()` with the driver inventory. See [GPU discovery](python-api.md#gpu-discovery) for the difference between Linux DRM and AI-Z indices.

## Stream GPU and inference metrics

Use `aiz.dmon()` for regular GPU polls. It keeps one reader per session, including the history needed for interval counters. The first sample arrives immediately. Each round yields a list, which is empty on a host without visible GPUs.

```python
import aiz

for devices in aiz.dmon(interval=0.5, count=4):
    for gpu in devices:
        print(gpu.index, gpu.vram_util_pct, gpu.memory_activity_pct, gpu.pcie_load_pct)
```

To compare GPU activity with inference throughput, feed the response body from each server’s `/metrics` endpoint to its own `aiz.InferenceSampler()`. This example replays two readings two seconds apart.

```python
import aiz

server = aiz.InferenceSampler()
server.sample("vllm:generation_tokens_total 50", timestamp=10)
reading = server.sample("vllm:generation_tokens_total 90", timestamp=12)
if reading is not None:
    print(reading.engine, reading.generation_tps)
```

The counter increased by 40 tokens over two seconds, so the result is 20 tokens/s. For live responses, omit `timestamp` to use the monotonic clock. See [sampling sessions](python-api.md#sampling-sessions) for process monitoring and llama.cpp slots.

## Log a short run

Save this as `monitor.py` and run `python monitor.py > samples.csv` alongside your workload. This example writes one row per sample for ten samples. It records the highest reported GPU load, leaving the cell empty if no GPU reports utilization.

```python
import csv
import sys
import time
import aiz

writer = csv.writer(sys.stdout)
writer.writerow(["elapsed_s", "cpu_pct", "ram_gib", "max_gpu_pct"])
metrics = aiz.Metrics()
metrics.prime()
start = time.monotonic()

for _ in range(10):
    time.sleep(1)
    sample = metrics.sample()
    ram = sample["ram"]
    loads = [gpu.util_pct for gpu in sample["gpus"]
             if gpu.util_pct is not None]
    writer.writerow([
        round(time.monotonic() - start, 3),
        sample["cpu_pct"],
        ram.used_gib if ram is not None else None,
        max(loads, default=None),
    ])
```

Use measured elapsed time because the collectors themselves take time. For a training loop, prime once before the loop and sample every few steps, recording the step number alongside the readings.

## Run benchmarks

Install the development checkout with `python -m pip install ./python` to use the benchmark API. The 0.5.1 release predates these functions. You can check which GPU backends support FP32 without starting any workloads, then run just the CPU memory copy test.

```python
import json
import aiz

for test in aiz.list_benchmarks(device="gpu", metrics=["fp32"]):
    print(test["device"], test["backend"], test["error"] or "ready")

results = aiz.benchmark(device="cpu", metrics=["memory"])
print(json.dumps(results, indent=2, allow_nan=False))
```

If GPU 0 is an AMD device, try `aiz.benchmark(gpu=0, backend="hip", metrics=["fp32", "vram_read"])`. Check `success` before using a result. See the [benchmark API](python-api.md#benchmarks) for progress callbacks, HTML reports and units.

Use `aiz.list_benchmarks(category="projections")` to find metric keys without running any tests. This example runs the [Q4_K FFN expansion](benchmarks.md#projection-shapes-and-formats) on each available backend for GPU 0.

```python
import aiz

for row in aiz.benchmark(category="projections", gpu=0, metrics=["ffn_up_q4_k"]):
    print(row["backend"], row["summary"] if row["success"] else row["error"])
```

## Choose a collector

Use `Metrics` for related readings or call just the function you need, such as `aiz.sample_ram()`. The rate collectors keep state per thread. Calling `sample_cpu()` between two `Metrics.sample()` calls changes the CPU baseline for the next sample on that thread. See the [API reference](python-api.md) for the exact return types.
