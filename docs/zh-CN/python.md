# Python 指南

在 Linux 上用 `aiz` 从 Python 进程采集硬件指标。该包通过原生绑定调用与终端应用相同的 C++ 采集器，无需另开终端运行 AI-Z。

## 安装库 {#install-the-library}

[PyPI 软件包](https://pypi.org/project/ai-z/)提供 Linux x86-64 上适用于 CPython 3.9 至 3.12 的 wheel。安装 **ai-z**，导入 **aiz**。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade ai-z
python -c "import aiz; print(aiz.__version__)"
```

如果用过旧版 0.3.1 包安装的命令，请在升级前另行安装[独立应用](installation.md)，用于查看仪表盘、检查进程和运行基准测试。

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

缺失值为 `None`。零是有效值，格式化前请显式判断。没有基线时，首次速率采样可能返回零或 `None`。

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

## 选择采集器 {#choose-a-collector}

用 `Metrics` 获取一组相关读数，或仅调用需要的函数，如 `aiz.sample_ram()`。速率采集器按线程维护状态。在两次 `Metrics.sample()` 之间调用 `sample_cpu()` 会改变该线程下次采样的 CPU 基线。返回类型见 [API 参考](python-api.md)。
