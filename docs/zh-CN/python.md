# Python 指南

在 Linux 上用 `aiz` 从 Python 进程采集硬件指标。该包通过原生绑定调用与终端应用相同的 C++ 采集器，无需另开终端运行 AI-Z。

## 安装库 {#install-the-library}

[PyPI 软件包](https://pypi.org/project/ai-z/)名为 **ai-z**，导入时使用 **aiz**。0.5.1 的 wheel 构建面向 Linux x86-64 上的 CPython 3.9 至 3.14。要从尚未发布的源码安装，请准备 C++20 工具链，在仓库根目录运行 `python -m pip install ./python`。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade ai-z
python -c "import aiz; print(aiz.__version__)"
```

如果用过旧版 0.3.1 包安装的命令，升级前请另行安装[独立应用](installation.md)，以便继续使用终端仪表盘。

## 首次采样 {#take-your-first-sample}

CPU 使用率和 I/O 速率需要两次观测。先初始化采集器，让任务运行一段时间，再在同一线程采样。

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

没有基线时，CPU 利用率、磁盘和网络速率返回 `None`。计数器重置也可能导致读数缺失。零表示测得的活动量为零。格式化前请显式判断是否为 `None`。

在 0.5.1 中，使用 `aiz.to_dict(sample)` 可导出上面的读数，无需再次采样。要采集一份可直接写入 JSON 的新读数，请调用 `aiz.snapshot()`。

```python
import json
import aiz

print(json.dumps(aiz.snapshot(), allow_nan=False))
```

## 检查所有 GPU {#inspect-every-gpu}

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

没有可见 GPU 时循环也能正常运行。若缺少设备，将 `aiz.enumerate_gpus()` 与驱动的设备列表对照。Linux DRM 与 AI-Z 序号的区别见 [GPU 发现](python-api.md#gpu-discovery)。

## 连续采集 GPU 和推理指标 {#stream-gpu-and-inference-metrics}

使用 `aiz.dmon()` 定期采集 GPU 指标。每个会话复用同一个采集器，保留计算区间指标所需的历史读数。首次采样立即进行。每轮返回一个列表，没有可见 GPU 时列表为空。

```python
import aiz

for devices in aiz.dmon(interval=0.5, count=4):
    for gpu in devices:
        print(gpu.index, gpu.vram_util_pct, gpu.memory_activity_pct, gpu.pcie_load_pct)
```

要对比 GPU 活动和推理吞吐量，请为每台服务器创建独立的 `aiz.InferenceSampler()`，传入其 `/metrics` 端点的响应正文。下例重放两次相隔两秒的采样。

```python
import aiz

server = aiz.InferenceSampler()
server.sample("vllm:generation_tokens_total 50", timestamp=10)
reading = server.sample("vllm:generation_tokens_total 90", timestamp=12)
if reading is not None:
    print(reading.engine, reading.generation_tps)
```

两秒内计数增加了 40 个 token，因此结果为每秒 20 个 token。实时采样时可省略 `timestamp`，使用单调时钟。进程监控和 llama.cpp 槽位的用法见[采样会话](python-api.md#sampling-sessions)。

## 记录一段运行数据 {#log-a-short-run}

保存为 `monitor.py`，在运行任务的同时执行 `python monitor.py > samples.csv`。示例采集十次，每次写一行，记录各 GPU 报告的最高负载。若没有 GPU 报告使用率，则留空。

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

采集本身需要时间，请使用实测经过时间。训练时可在循环前初始化一次，每隔几步采样，将步数与读数一同记录。

## 运行基准测试 {#run-benchmarks}

要使用基准测试 API，请在开发版源码根目录运行 `python -m pip install ./python`。已发布的 0.5.1 版尚未提供这些函数。可以先查询哪些 GPU 后端支持 FP32，这一步不会运行测试负载。然后只运行 CPU 内存复制测试。

```python
import json
import aiz

for test in aiz.list_benchmarks(device="gpu", metrics=["fp32"]):
    print(test["device"], test["backend"], test["error"] or "ready")

results = aiz.benchmark(device="cpu", metrics=["memory"])
print(json.dumps(results, indent=2, allow_nan=False))
```

如果索引为 0 的设备是 AMD GPU，可以用 `aiz.benchmark(gpu=0, backend="hip", metrics=["fp32", "vram_read"])` 运行指定测试。使用结果前请检查 `success`。有关进度回调、HTML 报告和单位，请参阅[基准测试 API](python-api.md#benchmarks)。

用 `aiz.list_benchmarks(category="projections")` 可以在不运行测试的情况下查看指标键。以下示例在 GPU 0 的每个可用后端测量 [Q4_K FFN 升维](benchmarks.md#projection-shapes-and-formats)。

```python
import aiz

for row in aiz.benchmark(category="projections", gpu=0, metrics=["ffn_up_q4_k"]):
    print(row["backend"], row["summary"] if row["success"] else row["error"])
```

## 选择采集器 {#choose-a-collector}

用 `Metrics` 获取一组相关读数，或仅调用需要的函数，如 `aiz.sample_ram()`。速率采集器按线程维护状态。在两次 `Metrics.sample()` 之间调用 `sample_cpu()` 会改变该线程下次采样的 CPU 基线。返回类型见 [API 参考](python-api.md)。
