# 命令行参考

在 Windows 11 x64 上，`ai-z` 打开**实验性图形界面**。在 Windows 终端中，`ai-z dmon` 持续输出 GPU 指标，`ai-z benchmark` 运行基准测试。终端仪表盘及其快捷键适用于 Linux。

以下仪表盘、快照及配置命令适用于 Linux。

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
| `u` | GPU、显存控制器（`mem`）、编码器、解码器、视频、SM 和可读取的 Intel DRM 客户端活动 |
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
| `i` | Intel 引擎和执行单元（EU）活动率、显存和 Xe Link 带宽、封装功耗和能耗、突发和峰值功率限制、板卡和稳压器温度、降频原因 |
| `q` | Intel RAS 错误、离线显存页数、ECC 模式和设备健康状态。`_cor` 表示可纠正，`_unc` 表示不可纠正。显存 ECC 错误数见 `e` 组。 |

使用 Intel GPU 时，可运行 `ai-z dmon -s uciq -c 3 --csv`。AI-Z 在运行时加载 Level Zero Sysman。Linux 还会读取 `xe` 或 `i915` 的 sysfs 和 hwmon。Windows 通过 IGCL 匹配显卡。可用计数器取决于驱动、硬件和权限。首次采样为速率计算建立基准。单次快照或 Python 调用会在需要时进行一次短暂的额外采样。

使用 Sysman 引擎计数器时，`engsrc` 列显示 `device`。如果 Linux 上无法使用这些计数器，`clients` 表示仅统计 AI-Z 能通过 `/proc` 读取的 DRM 客户端。其他用户或短时进程的负载可能未计入。快照和 Python 会在 `source` 末尾加上 `+fdinfo`。GPU 整体利用率仍单独测量。`u` 组的 `clients` 列显示这些客户端中最繁忙引擎类别的利用率。

组 `i` 还显示可用显存（`free`，MiB）和可配置的整卡功率上限最大值（`maxlim`，W）。在可纠正和不可纠正错误的计数均可用时，组 `q` 会分别显示缓存和非计算单元的错误总数（`cache_tot`、`noncomp_tot`）。

`memrd` 和 `memwr` 使用十进制 MB/s。`membw` 为两者之和除以峰值带宽，驱动未提供峰值时该项不可用。`vram` 表示显存容量占用率。`xerx` 和 `xetx` 汇总可读取的 Xe Link 端口流量。`pkgpwr` 和 `pkgmj` 表示 GPU 封装的功耗和能耗，应与整卡数据分开看。`reason` 可同时显示多种 GPU 降频原因，例如 `PL1+thermal`。

在 Linux 上，要通过 Level Zero 原生接口启用执行单元性能分析，请打开 **F4 → 采样 → Intel EU 性能分析**，按 **空格键** 启用，按 **S** 保存并重启 AI-Z。也可以在 `config.ini` 中设置 `intelEuProfiling=true`。此选项默认关闭，适用于仪表板、`dmon` 的 `i` 组和快照。

启动时显式设置的 `ZET_ENABLE_METRICS=0` 或 `ZET_ENABLE_METRICS=1` 优先于保存的设置。驱动必须提供兼容的基于时间采样的指标组，并允许访问 GPU 性能计数器。其他性能分析工具可能已占用这些计数器。单次测试方法见 [Linux Xe 权限](gpus/intel.md#linux-xe-permissions)。

`euact`、`eustall` 和 `euidle` 分别显示执行单元的活动、停顿和空闲时间占比。AI-Z 直接读取 EU 或 XVE 计数器。如果驱动仅提供活动和停顿占比，AI-Z 会用 100% 减去两者之和来计算空闲占比。首次采样时打开指标流。`ai-z dmon` 命令用 `-` 表示不可用的读数。

在 Linux 上使用 AMD 显卡时，可运行 `ai-z dmon -s ubalhx -c 2 --csv`。`pstate` 列可以显示 `auto` 等策略。`h` 和 `x` 组的单位与含义见 [AMD 指标参考](gpus/amd.md#amd-metric-reference)。如果缺少读数，请[检查驱动和传感器访问权限](gpus/amd.md#enable-more-readings)。

在 Windows 上，支持 ADLX 的构建可读取 AMD 风扇转速（RPM）、电压、热点温度和显存温度。驱动提供整卡功耗时，该值包含显存功耗。

在支持的 NVIDIA GPU 上，用 `ai-z dmon -s brlafv -c 2 --csv` 可同时采集这些计数器、风扇转速和当前降频状态。将同一块 GPU 前后两次的 `energy` 读数相减，再除以 1000 即可得到能耗（焦耳）。跳过计数器发生重置的采样区间。`thermal` 策略计数器记录的时间可能与 `swtherm` 和 `hwtherm` 重叠，请勿相加。各列的单位见 [NVIDIA 指标参考](gpus/nvidia.md#nvidia-metric-reference)。如果 `sm` 始终没有读数，请[检查 SM 活动监测设置](gpus/nvidia.md#enable-sm-activity)。

短横线（`-`）表示读数不可用。部分速率需要两次采样才能计算。用 `-o D` 显示本地日期，`-o T` 显示本地时间，`-o DT` 同时显示两者。CSV 默认在列名中包含单位。用 `--format csv,nounit` 省略单位，或用 `--format csv,noheader` 只输出数据行。运行 `ai-z dmon --help` 查看全部选项。

## JSON 快照 {#json-snapshots}

不打开仪表盘，直接将一次采样写入文件。

```sh
ai-z --snapshot > snapshot.json
```

JSON 对象包含 UTC 时间戳 `timestamp` 和 `devices` 数组。按 `device_type` 选择条目。读数包含单位字符串，缺少字段表示数据不可用。对 GPU 而言，`vram_util` 和旧字段 `mem_util` 表示显存占用率，`memory_activity` 表示内存控制器活动。

AI-Z 在输出首个快照前先用一小段时间测量 CPU、磁盘和网络计数器的变化。无效的采样区间没有读数。磁盘、网络和 PCIe 单向速率使用 MiB/s（每秒 1,048,576 字节）。旧版将这些数值标为 MB/s。数值和字段名保持不变。

在支持的 GPU 上，`energy` 以 mJ 为单位，`power_cap_time` 等降频时长以 ns 为单位，`bar1_used` 和 `bar1_total` 以字节为单位。

Intel 快照包含各引擎的 `engine_*` 活动率、各端口的 `xe_link_port_*` 速率（MB/s）和 `ras_*` 整数计数。`memory_bandwidth_util` 表示带宽利用率。

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

用 `ai-z --snapshot --snapshot-loop 1000` 或 `ai-z --snapshot --snapshot-loop=1000` 每秒采样一次，按 **Ctrl+C** 停止。默认间隔为 500 ms，最小为 10 ms。在终端中会原地刷新。重定向时每行输出一个 JSON 对象，可用 `ai-z --snapshot --snapshot-loop 1000 > samples.jsonl` 保存日志。

## 报告 {#reports}

- `ai-z --hardware` 打印硬件报告并退出。
- `ai-z benchmark` 运行所有可用的[基准测试](benchmarks.md#run-the-suite)，打印结果表并退出。
- `ai-z --bench-report` 运行[基准测试套件](benchmarks.md)并打印 HTML 保存路径。仅导出已有结果时，在 Benchmarks 页按 **2**。

## Windows 诊断 {#windows-diagnostics}

运行 `ai-z dmon -s uciq -c 3` 查看 GPU 指标。在 Windows 11 实验性图形界面的「硬件」页可以查看设备和驱动信息。

## 配置文件 {#configuration-files}

运行 `ai-z --agent paths` 查看当前配置和视图目录。Linux 默认使用 `~/.config/ai-z/`，若设置了 XDG 配置目录则使用 `$XDG_CONFIG_HOME/ai-z/`。设置保存在 `config.ini`，导入的布局在 `views/`。外部编辑后请重启 AI-Z。
