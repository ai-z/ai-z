# NVIDIA GPU

在运行工作负载时，使用 DMON 对比 GPU 活动、显存占用、功耗和频率限制。AI-Z 从已安装的驱动加载 NVIDIA 管理库（NVML）。

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s pucmt -c 5 -d 1
```

第一条命令列出 GPU 编号。将第二条命令中的 `0` 换成目标 NVIDIA GPU 的编号，即可每秒采样一次，共采样五次。短横线（`-`）表示缺少读数，零是有效的测量值。各组及其单位见[指标参考](#nvidia-metric-reference)。

## 比较利用率和显存 {#compare-utilization-and-memory}

- **GPU 有多忙？** `util` 表示有内核在运行的时间占比，`sm` 表示处于忙碌状态的流式多处理器（SM）所占的比例。小型内核可以让 `util` 保持在高位，同时仍有许多 SM 空闲。
- **模型是否在传输数据？** 在两次请求之间，模型可能仍占用大量显存，导致 `vram` 居高不下，而 `mem` 已降至接近零。观察 `rxpci` 和 `txpci` 可了解 PCIe 传输情况。在 Linux 仪表板中按 **F5** 可查看 [GPU 进程](../processes.md)。

## 检查功率和频率限制 {#check-power-and-clock-limits}

```sh
ai-z dmon -i 0 -s pcbrvfla -c 5 -d 1 --csv
```

当 `pclk` 下降时，比较 `pwr` 与 `limit`，并查看 `gtemp` 和 `throt`。短暂的降频可能在两次采样之间就已结束。`r` 组以纳秒为单位记录累计时间。如果 `pwrcap` 在一秒内增加 250,000,000，说明功率限制生效了 250 毫秒。温度相关计数器可能重叠，请勿相加。

比较 `avgpwr` 和 `instpwr` 可发现短时功率峰值。将同一 GPU 相邻两次 `energy` 读数之差除以 1000，即可得到以焦耳为单位的能耗。跳过计数器重置的区间。

## 启用 SM 活动监测 {#enable-sm-activity}

选择 `u` 组时，AI-Z 会自动请求 `sm`。请使用普通账户运行以下命令，查看**第二次和第三次采样**。

```sh
ai-z dmon -i 0 -s u -c 3 -d 0.5 --csv
```

首次采样用于建立基准。[NVML GPU 性能监测（GPM）](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmFunctions.html)需要两次成功的采样，且间隔须大于 100 毫秒。如果 `sm` 显示数值（包括零），说明已有访问权限。这是 AI-Z 请求的唯一一项 GPM 指标。

### 检查 GPM 数据流 {#check-the-gpm-stream}

如果 `sm` 始终没有读数，请先检查 GPU 和驱动。根据 NVIDIA 文档，只有支持 GPM 的 Hopper 及更新架构的 GPU 才能提供此功能。许多 GeForce 显卡可以报告 `util`，但无法单独报告 SM 活动。

运行 [`nvidia-smi`](https://docs.nvidia.com/deploy/nvidia-smi/) 命令时请使用 NVIDIA 的编号。如果编号不同，可将第一条命令输出的 PCI 地址与[硬件](../hardware.md#gpu-specifications)页面（在 Linux 仪表板中按 **F2**）上的地址进行比对。

```sh
nvidia-smi --query-gpu=index,pci.bus_id,name,driver_version --format=csv
nvidia-smi gpm -i 0 -g
```

支持该功能的 Linux 系统和使用 TCC 模式的 Windows 系统可以控制数据流。如果驱动提示 **No GPM capable devices found**，请保持权限不变。如果工具无法识别命令，说明该版本不提供这项检查。

如果数据流**已禁用**，管理员可运行 `nvidia-smi gpm -i 0 -s 1` 为这张卡启用数据流。用 `-g` 再次确认状态，然后以普通账户重新采样三次。如需恢复原来的禁用状态，请以管理员身份运行 `nvidia-smi gpm -i 0 -s 0`。

在 Linux 上，请将 AI-Z 的 `sm` 与以下命令输出的 **smutil**（GPM 指标 2）进行比较。NVIDIA 工具中的常规 **sm** 列表示 GPU 忙碌时间占比。该命令还会请求 [SM 占用率（3）、Tensor Core 活动（5）和显存带宽利用率（10）](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html)。AI-Z 不显示这三项指标。

```sh
nvidia-smi dmon -i 0 --gpm-metrics 2,3,5,10 -c 3
```

### Linux 计数器权限 {#linux-counter-permissions}

[NVIDIA 性能分析权限](https://developer.nvidia.com/ERR_NVGPUCTRPERM)控制对受限性能计数器的访问，与 GPM 数据流开关相互独立。仅凭短横线无法判断是否缺少权限。对于支持该功能的 GPU，管理员可检查已加载的驱动设置，并使用系统中安装的可信 AI-Z 运行一次，与普通账户的采样结果对比。

```sh
grep RmProfilingAdminOnly /proc/driver/nvidia/params
sudo ai-z dmon -i 0 -s u -c 3 -d 0.5 --csv
```

如果管理员也缺少相同的读数，请保持策略不变。值为 `0` 时，所有用户均可进行性能分析。值为 `1` 时，默认仅允许特权用户进行性能分析。如果只需采样一次，建议保留此限制。放宽权限可能会暴露其他用户的 GPU 活动。

- **共享主机。** 对于 R610 及更新版本的驱动，管理员可向指定账户授予 `profiler-device` 的读取权限。请按照 [NVIDIA 的单用户授权说明](https://developer.nvidia.com/ERR_NVGPUCTRPERM)查找设备节点并授权。
- **专用机器。** 如果提权测试确认存在权限问题，且所有本地用户均可信，管理员可在 `/etc/modprobe.d/nvidia-profiling.conf` 中设置以下选项。如果已有该选项，请直接修改，避免重复定义。

```ini
options nvidia NVreg_RestrictProfilingToAdminUsers=0
```

如果驱动从初始内存盘加载，请先重建内存盘。在 Debian 或 Ubuntu 上运行 `sudo update-initramfs -u -k all`，在 Red Hat 系统上运行 `sudo dracut --regenerate-all -f`。重启后再次检查驱动实际加载的值，并以普通账户重试。要恢复限制，请将该选项设为 `1`，按需重新构建内存盘并重启。

### Windows 计数器权限 {#windows-counter-permissions}

如果 NVIDIA 工具报告 `ERR_NVGPUCTRPERM`，请选择**以管理员身份运行**打开终端，重新执行上面的三次采样命令。如果提权后结果没有变化，请保留当前权限。在所有用户均可信的专用机器上，管理员可更改[驱动设置](https://developer.nvidia.com/ERR_NVGPUCTRPERM)。

- **NVIDIA App 11.0.6 及更新版本。** 打开 **系统 → 高级 → 开发者 → 管理 GPU 性能计数器**，允许所有用户访问。
- **NVIDIA 控制面板**（如有）。在**桌面**菜单中勾选**启用开发者设置**。打开 **开发者 → 管理 GPU 性能计数器**，允许所有用户访问并选择**应用**。

在普通终端中重试。如需恢复限制，请重新选择仅限管理员访问的选项。这些设置无法让原本不支持 GPM 的 GPU 获得该功能。

## NVIDIA 指标参考 {#nvidia-metric-reference}

将组字母组合后传给 [`ai-z dmon -s`](../cli.md#gpu-monitoring)。下表列出 AI-Z 通过 NVML 读取或根据其读数计算出的列。`-s all` 还包括其他厂商的字段。AI-Z 的 NVIDIA 采集器不会填充 `mtemp`、`hot`、`vid` 和 ECC 计数器。

在 Linux 仪表板中按 **3** 打开 DMON，按 **Tab** 选择一张 GPU，按 **V** 选择显示的列。当前显示范围内的 GPU 首次报告数值之前，该列保持隐藏，开关显示为灰色。

### GPU 和媒体引擎 {#gpu-and-media-engines}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `u` | `util` | % | 至少有一个 GPU 内核在运行的时间占比。 |
| `u` | `sm` | % | 忙碌的流式多处理器所占的平均比例。需要 GPM。 |
| `u` | `enc` | % | 视频编码引擎利用率。 |
| `u` | `dec` | % | 视频解码引擎利用率。 |
| `a` | `jpeg` | % | JPEG 引擎利用率。 |
| `a` | `ofa` | % | 光流加速器利用率。 |

### 显存和 BAR1 {#memory-and-bar1}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `u` | `mem` | % | 读写显存的时间占比。 |
| `m` | `used` | MiB | 已用显存。 |
| `m` | `total` | MiB | 驱动报告的显存总量。 |
| `m` | `vram` | % | 已用显存占总量的比例。 |
| `i` | `free` | MiB | 总显存减去已用显存。AI-Z 也会为 NVIDIA GPU 计算此值。 |
| `l` | `bar1` | MiB | BAR1 窗口已用空间。该窗口将显存映射给 CPU 或对等设备访问。 |
| `l` | `bar1total` | MiB | BAR1 窗口的总大小。 |

### 频率和散热 {#clocks-and-cooling}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | 当前图形核心频率。 |
| `c` | `mclk` | MHz | 当前显存频率。 |
| `a` | `vclk` | MHz | 当前视频引擎频率。 |
| `b` | `pstate` | — | 当前性能状态。P0 为最高性能状态。 |
| `p` | `gtemp` | °C | GPU 温度。 |
| `f` | `fan` | % | 驱动请求的目标风扇转速百分比。 |
| `f` | `rpm` | RPM | 第一个风扇的实测转速。 |

### 功率和能耗 {#power-and-energy}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `p` | `pwr` | W | 主要功率读数。取平均值的方式因 GPU 而异。 |
| `b` | `limit` | W | 当前 GPU 功率上限。 |
| `b` | `avgpwr` | W | 驱动测量时间窗口内的平均功率。 |
| `b` | `instpwr` | W | 瞬时功率。 |
| `b` | `energy` | mJ | 设备累计能耗。 |

### 频率限制 {#clock-limits}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `v` | `throt` | 0/1 | 是否触发功率限制、温度限制、硬件降频或外部电源制动。仅因空闲而降频时为零。 |
| `r` | `pwrcap` | ns | 功率限制生效的累计时间。 |
| `r` | `thermal` | ns | 温控策略限制频率的累计时间。 |
| `r` | `swtherm` | ns | 软件因温度过高而降频的累计时间。 |
| `r` | `hwtherm` | ns | 硬件因温度过高而降频的累计时间。 |
| `r` | `hwbrake` | ns | 外部电源制动信号生效的累计时间，例如电源发出的信号。 |

### PCIe 流量和链路 {#pcie-traffic-and-link}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `t` | `rxpci` | MiB/s | GPU 接收数据的速率。 |
| `t` | `txpci` | MiB/s | GPU 发送数据的速率。 |
| `t` | `pcie` | GB/s | 双向总传输速率。 |
| `t` | `est` | 0/1 | 是否为估算值。直接读取 NVML 速率时为零。 |
| `l` | `gen` | — | 协商确定的 PCIe 代际。 |
| `l` | `lanes` | — | 协商确定的通道数。 |
| `l` | `replays` | 次 | 自重置以来的 PCIe 累计重传次数。 |
| `x` | `cap` | GB/s | 当前代际和链路宽度下的理论单向带宽。 |
| `x` | `link` | % | 较忙方向的传输速率占单向带宽的比例。 |
| `x` | `pcie_mode` | — | 计数器状态。`RX/TX` 表示收发两个方向都有读数。 |

## 快照详情 {#snapshot-details}

在 Linux 上，用 [`ai-z --snapshot`](../cli.md#json-snapshots) 获取单次读数。检查 `source` 是否为 `nvml`。缺少读数的字段会省略。`sm` 需要连续采样，请使用 DMON 查看。[Python API](../python-api.md#gputelemetry) 提供数值形式的读数。

| DMON | 快照字段 | Python 属性 |
| --- | --- | --- |
| `mem` | `memory_activity` | `memory_activity_pct` |
| `vram` | `vram_util` 和旧字段 `mem_util` | 根据 `vram_used_gib` 和 `vram_total_gib` 计算 |
| `bar1`、`bar1total` | `bar1_used`、`bar1_total`，单位为字节 | `bar1_used_bytes`、`bar1_total_bytes` |
| `energy` | `energy`，单位为 mJ | `energy_mj` |
| `pwrcap` | `power_cap_time`，单位为 ns | `power_cap_ns` |
