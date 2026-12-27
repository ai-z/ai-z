# AMD GPU

运行负载时，可用 DMON 对照查看 GPU 利用率、显存占用、功率和频率限制。AI-Z 会自动读取可用的 AMD 传感器。如果某列一直没有读数，请参阅[获取更多读数](#enable-more-readings)。

## 检查运行中的负载 {#check-a-workload}

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s pucmfb -c 5 -d 1
```

第一条命令列出 GPU 编号。将第二条命令中的 `0` 换成 AMD GPU 的编号，即可每秒采样一次，共五次。短横线（`-`）表示无法获取读数。零是实测值。

对照查看 `util`、`mem` 和 `vram`。例如，在两次请求之间，模型仍可能占用 93% 的显存，而显存控制器利用率已降至 0%。在 Linux 仪表板中按 **F5** 可查看哪些 [GPU 进程](../processes.md)占用了显存。

## 排查降频 {#investigate-a-clock-drop}

```sh
ai-z dmon -i 0 -s cpbvh -c 5 -d 1 --csv
```

当 `pclk` 下降时，将 `pwr` 与 `limit` 对比，并检查 `gtemp`、`hot` 和 `mtemp`。`throt` 为 1 表示固件报告某项限制正在生效。仅凭该标志无法判断 GPU 是否过热。

在 Linux 上，`h` 组可以显示两次轮询之间短暂生效的限制。比较同一块 GPU 的相邻两行。如果 `samples` 增加了 1,000，而 `ppt` 增加了 150，说明 **15% 的固件采样**受到封装功率上限的限制。跳过计数器重置或 `samples` 未增加的区间。每个固件采样周期的时长并不固定。

## 获取更多读数 {#enable-more-readings}

无需在 AI-Z 中为 AMD 传感器开启性能分析。可从 [AMD 指标参考](#amd-metric-reference)中选择更多列。能否获取读数取决于 GPU、驱动、固件、权限和 AI-Z 的构建选项。

### Linux 驱动和固件 {#linux-driver-and-firmware}

先用普通用户账号运行以下命令。即使没有安装 ROCm，Linux 也能通过 `amdgpu` 驱动提供传感器读数。

```sh
ai-z --snapshot
ai-z dmon -i 0 -s uaehtlx -c 3 -d 1 --csv
```

在快照中找到该 GPU 的 `pci_slot` 和 `source`。AI-Z 先尝试 `amd-smi`，再使用旧版 `rocm-smi` 补充缺少的基本读数。其余读数由 `amdgpu-sysfs` 提供，包括硬件监控接口和固件表。快照只列出主要采集器，一次采样可同时使用这三个来源。

如果 `h` 组或 PCIe 流量一直没有读数，请将下面的 `0000:01:00.0` 换成该 GPU 的 PCI 地址。AI-Z 的 GPU 编号可能与 Linux 显卡编号不同。

```sh
gpu=/sys/bus/pci/devices/0000:01:00.0
readlink "$gpu/driver"
ls -l "$gpu/" | grep -E 'gpu_metrics|pcie_bw|hwmon|ras'
od -An -tu1 -j2 -N2 "$gpu/gpu_metrics"
```

驱动链接的目标路径应以 `amdgpu` 结尾。最后一条命令读取[固件表](https://docs.kernel.org/gpu/amdgpu/thermal.html#gpu-metrics)的格式版本和修订号。例如，`1 3` 表示 v1.3。在 v1 系列中，v1.4 新增了 PCIe 双向总流量，v1.5 新增了 JPEG 利用率，v1.6 新增了 `h` 组计数器。具体设备仍可能缺少部分字段。

例如，在使用 v1.3 且没有 `pcie_bw` 文件的 Radeon AI PRO R9700 上，DMON 可以同时显示 Gen4 x16 链路和 `No traffic counters`。更改权限无法补上这些计数器。

### Linux 上的 AMD SMI 和访问权限 {#linux-amd-smi-and-permissions}

要获取整卡 ECC 计数和更多板卡读数，请[安装与驱动匹配的 AMD SMI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/install/install.html)。如果已安装 [AMD SMI 命令行工具](https://rocm.docs.amd.com/projects/amdsmi/en/latest/how-to/amdsmi-cli-tool.html)，请找到与 `pci_slot` 匹配的 **BDF**，并在下方命令中使用该地址。AI-Z 直接加载库。

```sh
amd-smi list
amd-smi metric -g 0000:01:00.0
```

- **AMD SMI 工作正常，但 AI-Z 使用了备用来源。** [从源码构建](../amd-linux.md#build-options)时，先安装包括 `amd_smi/amdsmi.h` 在内的头文件，用 `-DAI_Z_ENABLE_AMD_SMI=ON` 配置，并在 CMake 输出中查找 `AMD SMI headers:`。重新构建后，检查 `./build/ai-z --snapshot` 的输出中是否有 `amd-smi`。AI-Z 会在系统库搜索路径和 `/opt/rocm/lib` 中查找主版本匹配的 `libamd_smi.so`。
- **AMD SMI 报告访问错误。** 对照 `id -nG` 的输出和 `ls -l /dev/dri /dev/kfd` 列出的所有者及所属组。如果缺少设备访问权限，请管理员按主机配置为你的账号授予所需的 [GPU 访问权限](https://rocm.docs.amd.com/en/latest/install/rocm.html)，通常是加入 `render` 和 `video` 组。注销并重新登录，然后以普通用户身份再次执行上述两项检查。
- **DMON 的 `pcie_mode` 列显示 `Permission denied`。** 检查是否有权读取上面的 `gpu_metrics` 和 `pcie_bw` 文件。加入设备所属组无法绕过 sysfs 文件的权限限制。

### Windows 上的 ADLX {#windows-adlx}

安装 [AMD 显示驱动](https://www.amd.com/en/support/download/drivers.html)，并使用支持 ADLX 的 AI-Z 构建。检查 GPU 的 `hot`、`mtemp`、`rpm` 和 `volt` 读数。

```powershell
ai-z dmon -i 0 -s pfcxl -c 3 -d 1 --csv
```

驱动提供 `amdadlx64.dll`。如果[从源码构建](../installation.md#build-from-source)，请下载 [ADLX SDK](https://gpuopen.com/adlx/)，在 Windows 的 CMake 命令中加入 `-DAI_Z_ADLX_ROOT=C:/src/ADLX`。路径应指向包含 `SDK/Include` 的目录。确认输出中有 `ADLX headers found`，重新构建，再用 `.\build\Release\ai-z.exe` 运行上面的命令。

ADLX 还可以提供 GPU 利用率、频率、显存、PCIe 链路信息和功率。AI-Z 优先使用包含显存功率的整卡功率。即使没有 ADLX，Windows 也能提供部分基本读数。AI-Z 目前只在 Linux 上提供 AMD 固件周期计数和实时 PCIe 流量。

## AMD 指标参考 {#amd-metric-reference}

将组字母组合后传给 [`ai-z dmon -s`](../cli.md#gpu-monitoring)。下表列出 AI-Z 能为 AMD GPU 读取或计算的列。每块 GPU 只提供其中一部分。`-s all` 还包括其他厂商的字段。

在 Linux 仪表板中按 **3** 打开 DMON，按 **Tab** 选择一块 GPU，按 **V** 选择显示的列。当前显示范围内的 GPU 首次报告数值之前，该列保持隐藏，开关显示为灰色。

### GPU 和媒体引擎 {#gpu-and-media-engines}

AI-Z 在 `vid` 中显示综合视频利用率。AMD 采集器将 `enc` 和 `dec` 留空。如果只有各引擎的独立读数，AI-Z 会取每类引擎中最高的利用率。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `u` | `util` | % | GPU 忙碌时间占比。 |
| `u` | `vid` | % | 综合多媒体利用率或 Video Core Next（VCN）引擎利用率。 |
| `a` | `jpeg` | % | JPEG 引擎利用率。 |

### 显存和系统内存 {#vram-and-system-memory}

CPU 可见显存是总显存的一部分。GPU 可通过图形地址转换表（GTT）使用系统内存。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `u` | `mem` | % | 显存控制器利用率。 |
| `m` | `used` | MiB | 已用显存。 |
| `m` | `total` | MiB | 驱动报告的显存总量。 |
| `m` | `vram` | % | 已用显存占总量的比例。 |
| `i` | `free` | MiB | 总显存减去已用显存。AI-Z 也会为 AMD GPU 计算此值。 |
| `x` | `visused` | MiB | 已用的 CPU 可见显存。 |
| `x` | `vistotal` | MiB | CPU 可见显存总量。 |
| `x` | `gtt` | MiB | 通过 GTT 使用的系统内存。 |
| `x` | `gtttotal` | MiB | GTT 总容量。 |

### 频率和散热 {#clocks-and-cooling}

同一时钟有多个实例时，AI-Z 使用第一个可用读数。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | 图形核心频率。 |
| `c` | `mclk` | MHz | 显存频率。 |
| `a` | `vclk` | MHz | 视频引擎时钟频率（VCLK）。 |
| `x` | `dclk` | MHz | 视频引擎 DCLK 频率。 |
| `x` | `socclk` | MHz | 片上系统（SoC）频率。 |
| `x` | `fclk` | MHz | 互连总线频率。 |
| `b` | `pstate` | — | 性能状态或策略，例如 `auto`。 |
| `p` | `gtemp` | °C | GPU 温度，通常来自边缘传感器。 |
| `p` | `hot` | °C | 热点温度或结温。 |
| `p` | `mtemp` | °C | 显存温度。 |
| `x` | `vrgfx` | °C | 图形核心稳压器温度。 |
| `x` | `vrsoc` | °C | SoC 稳压器温度。 |
| `x` | `vrmem` | °C | 显存稳压器温度。 |
| `f` | `fan` | % | 风扇控制信号的 PWM 占空比。 |
| `f` | `rpm` | RPM | 风扇实测转速。 |

### 功率和电压 {#power-and-voltage}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `p` | `pwr` | W | 主要功率读数。Linux 上优先使用平均功率。 |
| `b` | `limit` | W | 设置的功率上限。 |
| `b` | `avgpwr` | W | 设备测量时间窗口内的平均功率。 |
| `b` | `instpwr` | W | 瞬时功率。 |
| `b` | `energy` | mJ | 累计能耗。相邻两次采样的差值除以 1,000 即为能耗（焦耳）。跳过计数器重置的区间。 |
| `x` | `volt` | mV | 图形核心电压。 |
| `x` | `socvolt` | mV | SoC 电压。 |
| `x` | `memvolt` | mV | 显存电压。 |

### 固件限制 {#firmware-limits}

`h` 组统计固件采样周期。用[相邻两次轮询的差值](#investigate-a-clock-drop)计算某项限制生效的采样占比。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `v` | `throt` | 0/1 | 固件是否设置了任一降频标志。 |
| `h` | `samples` | 周期 | 固件采样总次数。 |
| `h` | `prochot` | 周期 | PROCHOT 过热信号生效的采样次数。 |
| `h` | `ppt` | 周期 | 受封装功率跟踪（PPT）限制的采样次数。 |
| `h` | `socketthm` | 周期 | 受插槽温度限制的采样次数。 |
| `h` | `vrthm` | 周期 | 受稳压器温度限制的采样次数。 |
| `h` | `hbmthm` | 周期 | 受高带宽内存（HBM）温度限制的采样次数。 |

### PCIe 流量和链路 {#pcie-traffic-and-link}

结合 `pcie_mode` 解读[流量读数](../custom-views/index.md#pcie-readings)。

- **`Sampling`** 表示正在等待首次[数据包计数](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw)，请至少等待一秒。**`Counter read failed`** 表示驱动没有返回可用的计数。
- **`Estimated RX/TX`** 假设每个数据包都使用最大有效载荷，可能高估小数据包的传输量。
- **`Combined only`** 表示固件仅提供双向总流量。AI-Z 将两个方向的读数留空，以总流量的一半作为较忙方向的流量下限。即使 `est` 为 0，估算的链路负载仍带有 `~` 标记。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `t` | `rxpci` | MiB/s | GPU 接收数据的速率。 |
| `t` | `txpci` | MiB/s | GPU 发送数据的速率。 |
| `t` | `pcie` | GB/s | 双向总传输速率。 |
| `t` | `est` | 0/1 | 1 表示估算流量，0 表示固件提供的总流量。 |
| `l` | `gen` | — | 协商确定的 PCIe 代际。 |
| `l` | `lanes` | — | 协商确定的通道数。 |
| `l` | `replays` | 次 | PCIe 累计重传次数。 |
| `x` | `cap` | GB/s | 当前代际和链路宽度下的理论单向带宽。 |
| `x` | `link` | % | 较忙方向的传输速率占单向带宽的比例。 |
| `x` | `pcie_mode` | — | 流量来源或速率不可用的原因。 |

### ECC 错误 {#ecc-errors}

AMD SMI 可以提供整卡错误计数。如果有缺失，AI-Z 会在 Linux 上检查 `ras/umc_err_count`。该文件只统计显存控制器的错误。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `e` | `ecc_cor` | 次 | 可纠正错误。 |
| `e` | `ecc_unc` | 次 | 不可纠正错误。 |
| `e` | `ecc_def` | 次 | 延迟错误。 |

## 快照详情 {#snapshot-details}

在 Linux 上，[`ai-z --snapshot`](../cli.md#json-snapshots) 会省略没有读数的字段。完整字段列表见 [Linux 上的 AMD GPU](../amd-linux.md#json-export)。该指南还介绍了 [Python 属性](../amd-linux.md#python-readings)和 [ROCm 基准测试](../amd-linux.md#rocm-benchmarks)。

| DMON | 快照字段 | Python 属性 |
| --- | --- | --- |
| `mem` | `memory_activity` | `memory_activity_pct` |
| `vram` | `vram_util` 和旧字段 `mem_util` | 根据 `vram_used_gib` 和 `vram_total_gib` 计算 |
| `gtt` | `gtt_used`，单位为 GiB | `gtt_used_gib` |
| `samples`、`ppt` | `sample_cycles`、`ppt_cycles` | `sample_cycles`、`ppt_cycles` |
| `pcie_mode` | `pcie_status` | `pcie_status` |
