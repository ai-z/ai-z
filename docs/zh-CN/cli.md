# 命令行参考

不带参数运行 `ai-z` 可打开终端界面。按 **F1** 并排查看快捷键和 **Params**。终端宽度不足 80 列时，按 **Tab** 切换列表。用 **↑**、**↓**、**Page Up** 或 **Page Down** 滚动。

在命令行用 `ai-z --help` 查看已安装版本的参数，用 `ai-z --version` 查看版本号。

## 仪表盘命令 {#dashboard-commands}

| 命令 | 行为 |
| --- | --- |
| `ai-z --debug` | 模拟时间线、进程和推理。基准测试仍在本机实际运行。 |
| `ai-z --view FILE` | 打开 JSON 布局，保留已保存的选择。 |
| `ai-z --check-view FILE` | 验证布局并退出。输入无效时返回非零状态码。 |
| `ai-z --lang zh-CN` | 选择简体中文。英语用 `en`。 |
| `ai-z --agent prompt` | 打印[编程助手](assistants.md)的设置提示词。其他资源包括 `guide`、`paths`、`schema` 和 `defaults`。 |

在源码目录试用 DMON 预设。

```sh
ai-z --check-view examples/views/dmon.json
ai-z --debug --view examples/views/dmon.json
```

## GPU 监控 {#gpu-monitoring}

`ai-z dmon` 先列出所有 GPU 的索引、型号和可获取的显存容量。采样行通过索引标识 GPU。首次采样立即执行，之后每秒采样一次，按 **Ctrl+C** 停止。CSV 和 `noheader` 模式会跳过 GPU 列表。

```sh
ai-z dmon
ai-z dmon -i 0 -s pucmt -d 0.5 -c 10
ai-z dmon -o DT -s umt --csv > gpu.csv
```

用 `-i 0,2` 选择 GPU 索引，`-d` 设置采样间隔（秒），`-c` 设置每块 GPU 的采样次数。第二个示例每隔半秒采集一次 GPU 0 的数据，共采集十次。

用 `-s` 组合指标组，默认为 `puc`。用 `-s all` 显示所有组。

| 组 | 读数 |
| --- | --- |
| `p` | 板卡功耗以及 GPU、显存和热点温度 |
| `u` | GPU、显存控制器（`mem`）、编码器、解码器、视频引擎和 SM 的利用率 |
| `c` | 显存和 GPU 时钟频率 |
| `m` | 已用显存和显存总量（MiB）以及显存占用率（`vram`，百分比） |
| `t` | PCIe 接收和发送速率（MiB/s）及总速率（GB/s）。`est` 为 1 时表示速率为估算值。 |
| `e` | 可纠正、不可纠正和延迟报告的 ECC 错误计数 |
| `v` | 降频状态（1 表示正在降频） |
| `f` | 风扇转速百分比和每分钟转数（RPM） |
| `b` | 性能状态或策略、功耗上限、平均和瞬时功耗（W），以及累计能耗（mJ） |
| `r` | 功耗和温度限制、软件和硬件热降频以及外部电源制动的累计时长（ns） |
| `l` | 协商的 PCIe 代数和通道数、复位以来的 PCIe 重传次数，以及 BAR1 已用和总容量（MiB） |
| `a` | JPEG 和光流引擎利用率（百分比）以及视频时钟频率（MHz） |
| `h` | AMD 固件采样总周期数以及受功耗和温度限制的周期数 |
| `x` | 图形核心、SoC 和显存电压，稳压器温度，SoC、互连和 DCLK 时钟频率，CPU 可见显存和 GTT，以及 PCIe 容量、负载和状态 |

在 Linux 上使用 AMD 显卡时，可运行 `ai-z dmon -s ubalhx -c 2 --csv`。`pstate` 列可以显示 `auto` 等策略。`h` 和 `x` 组的单位与含义见 [Linux 上的 AMD GPU](amd-linux.md)。

在 Windows 上，支持 ADLX 的构建可读取 AMD 风扇转速（RPM）、电压、热点温度和显存温度。驱动提供整卡功耗时，该值包含显存功耗。

在支持的 NVIDIA GPU 上，用 `ai-z dmon -s brlafv -c 2 --csv` 可同时采集这些计数器、风扇转速和当前降频状态。将同一块 GPU 前后两次的 `energy` 读数相减，再除以 1000 即可得到能耗（焦耳）。跳过计数器发生重置的采样区间。`thermal` 策略计数器记录的时间可能与 `swtherm` 和 `hwtherm` 重叠，请勿相加。

短横线（`-`）表示读数不可用。部分速率需要两次采样才能计算。用 `-o D` 显示本地日期，`-o T` 显示本地时间，`-o DT` 同时显示两者。CSV 默认在列名中包含单位。用 `--format csv,nounit` 省略单位，或用 `--format csv,noheader` 只输出数据行。运行 `ai-z dmon --help` 查看全部选项。

## JSON 快照 {#json-snapshots}

不打开仪表盘，直接将一次采样写入文件。

```sh
ai-z --snapshot > snapshot.json
```

JSON 对象包含 UTC 时间戳 `timestamp` 和 `devices` 数组。按 `device_type` 选择条目。读数包含单位字符串，缺少字段表示数据不可用。对 GPU 而言，`vram_util` 和旧字段 `mem_util` 表示显存占用率，`memory_activity` 表示内存控制器活动。

在支持的 GPU 上，`energy` 以 mJ 为单位，`power_cap_time` 等降频时长以 ns 为单位，`bar1_used` 和 `bar1_total` 以字节为单位。

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

用 `ai-z --snapshot --snapshot-loop 1000` 每秒刷新一次，按 **Ctrl+C** 停止。默认间隔 500 ms。此模式在采样间清屏。需要机器可读的日志时，请用单次快照或 [Python 采样器](python.md#log-a-short-run)。

## 报告 {#reports}

- `ai-z --hardware` 打印硬件报告并退出。
- `ai-z --benchmark` 运行所有可用的[基准测试](benchmarks.md#run-the-suite)，打印结果表并退出。
- `ai-z --bench-report` 运行[基准测试套件](benchmarks.md)并打印 HTML 保存路径。仅导出已有结果时，在 Benchmarks 页按 **2**。

## Windows 诊断 {#windows-diagnostics}

根据缺少的指标选择命令。便携版使用 `.\ai-z.exe`。

| 选项 | 诊断内容 |
| --- | --- |
| `--diag-pcie` | PCIe 链路详情 |
| `--diag-adlx` | AMD ADLX |
| `--diag-igcl`, `--diag-igcl-full` | Intel Graphics Control Library |
| `--diag-d3dkmt` | D3DKMT VRAM |
| `--diag-pdh-gpu` | Windows GPU 内存计数器 |

## 配置文件 {#configuration-files}

运行 `ai-z --agent paths` 查看当前配置和视图目录。Linux 默认使用 `~/.config/ai-z/`，若设置了 XDG 配置目录则使用 `$XDG_CONFIG_HOME/ai-z/`。设置保存在 `config.ini`，导入的布局在 `views/`。外部编辑后请重启 AI-Z。
