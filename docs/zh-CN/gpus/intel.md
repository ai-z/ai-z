# Intel GPU

通过 DMON 查看引擎活动、显存带宽、功耗和错误。AI-Z 直接读取 Intel 驱动提供的数据，无需安装 `xpu-smi`。

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s uciq -c 3 -d 0.5 --csv
```

第一条命令列出 GPU 编号。将 `0` 换成 Intel GPU 的编号。第二条命令对利用率、频率、Intel 计数器和硬件错误采样三次。计算速率需要两次采样。短横线表示缺少读数，零是有效值。

在 Linux 上，如果无法获取 Intel GPU 的整卡利用率，概览和时间线图表会显示 **Clients**。该百分比表示 AI-Z 可读取的 GPU 客户端中最繁忙引擎类别的利用率。其他会话或短时客户端的活动可能未被计入。运行 `ai-z dmon -s uiv -c 3` 可同时查看客户端活动、引擎活动和限频状态。

## 启用 EU 性能分析 {#enable-eu-profiling}

在 Linux 上，要查看执行单元（EU）处于活动、停顿和空闲状态的时间比例，请在 **F4 → 采样 → Intel EU 性能分析** 中按 **空格键** 启用该选项，按 **S** 保存并重启 AI-Z。此操作会在 [config.ini](../cli.md#configuration-files) 中设置 `intelEuProfiling=true`。该功能默认关闭。显式设置的 `ZET_ENABLE_METRICS=1` 或 `ZET_ENABLE_METRICS=0` 会覆盖本次进程的保存设置。

在 Windows 上，请在 PowerShell 中设置 `$env:ZET_ENABLE_METRICS = "1"`，然后在同一会话中运行 `ai-z dmon -s i -c 3 -d 0.5 --csv`。

如需在 Linux 上临时启用性能分析，可运行以下命令。

```sh
ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
```

查看目标 GPU 第二、三次采样的 `euact`、`eustall` 和 `euidle`。第一次采样用于打开 Level Zero 指标流。对于较新的 GPU，AI-Z 读取 `XVE_ACTIVE` 和 `XVE_STALL`。如果驱动未提供空闲时间，AI-Z 会用 100% 减去活动和停顿时间占比。

### Linux Xe 权限 {#linux-xe-permissions}

性能分析开关用于向驱动请求计数器。Linux 决定谁可以打开指标流。请先检查 [Xe 驱动设置](https://dgpu-docs.intel.com/configuration-and-optimization/profiling/pytorch-profiler/scope-profiler.html#requirements)。

```sh
sysctl dev.xe.observation_paranoid
```

如果当前值已经是 `0`，请保持原值，用普通用户身份尝试上面的命令。

**保留访问限制。** 当 [`dev.xe.observation_paranoid=1`](https://codebrowser.dev/linux/linux/drivers/gpu/drm/xe/xe_oa.c.html#2063) 时，即使 GPU 支持 EU 停顿计数器，普通用户也可能因权限不足而无法读取。管理员可以保持该值为 `1`，使用安装在系统中的可信 AI-Z 程序进行一次短时采样。以下命令仅为本次运行启用性能分析。

```sh
sudo env ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
```

**临时允许普通用户访问。** 在专用机器上，管理员可以将该值从 `1` 改为 `0`。这样一来，有设备访问权限的进程就能观察其他用户的 GPU 活动。在共享主机上须先征得管理员同意。请以普通用户身份采样，结束后立即恢复为 `1`，即使采样失败也要恢复。

```sh
sudo sysctl -w dev.xe.observation_paranoid=0
ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
sudo sysctl -w dev.xe.observation_paranoid=1
```

在 Linux 上，如果找不到指标组，请检查 [Intel 指标库](https://dgpu-docs.intel.com/configuration-and-optimization/profiling/pytorch-profiler/scope-profiler.html#requirements)。部分发行版将其打包为 `intel-metrics-discovery` 和 `intel-metrics-library`。

如果找不到 Xe 权限设置，请检查驱动。较早的 `i915` 驱动采用[另一项权限设置](https://github.com/intel/opencl-intercept-layer/blob/main/docs/mdapi.md)。Windows 使用自己的驱动权限。如果三项读数仍为空，请确认 Intel Level Zero 运行时提供基于时间采样的 EU 或 XVE 指标组，关闭其他 GPU 性能分析工具并重启 AI-Z。

## Windows 下的读数 {#windows-readings}

对于 Intel Arc 和 Iris GPU，AI-Z 可使用 Intel Graphics Control Library（IGCL）补充 Level Zero 缺失的读数。视驱动支持情况，可查看 GPU 使用率、GPU 和显存的频率与温度、风扇转速、功耗及降频原因。Windows D3DKMT 还可补充功耗、温度和显存频率读数。

如果看到 `PCIE:--`，请更新 Intel 显卡驱动，然后运行 `ai-z dmon -s l -c 3` 查看 `gen` 和 `lanes`。在部分系统上，IGCL 的 `ctlPciGetState()` 会返回[错误 `0x40000019`](https://github.com/intel/drivers.gpu.control-library/issues/115)。此时 AI-Z 会尝试通过 Windows SetupAPI 查询，但仍可能无法获取链路速率和宽度。

## Intel 指标参考 {#intel-metric-reference}

下表列出 AI-Z 可为 Intel GPU 采集的 DMON 列。将组字母传给 [`ai-z dmon -s`](../cli.md#gpu-monitoring)。`-s all` 还包括其他厂商的字段。每张卡能提供的指标取决于硬件、驱动和权限。只有三个 EU 百分比需要启用性能分析。

按 **3** 打开 DMON，按 **V** 配置各列。显示范围内的 GPU 首次报告数值之前，该列保持隐藏，开关显示为灰色。有多张卡时，按 **Tab** 可查看单张卡。之后即使暂时缺少读数，仍可切换该指标。

### 引擎和执行单元 {#engines-and-execution-units}

各引擎可以同时工作，请勿将百分比相加。AI-Z 取每类引擎报告的最高利用率。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `u` | `util` | % | GPU 总忙碌时间占比。缺少整卡数据时，可采用最繁忙引擎的值。 |
| `u` | `clients` | % | 可读取的 Intel DRM 客户端中，最繁忙引擎类别的利用率 |
| `i` | `compute` | % | 计算引擎利用率。 |
| `i` | `render` | % | 渲染引擎利用率。 |
| `i` | `copy` | % | 数据传输时复制引擎的利用率。 |
| `i` | `3d` | % | 3D 引擎利用率。 |
| `u` | `enc` | % | 视频编码引擎利用率。 |
| `u` | `dec` | % | 视频解码引擎利用率。 |
| `u` | `vid` | % | 驱动报告的媒体或编解码引擎综合利用率。 |
| `i` | `enhance` | % | 媒体增强引擎利用率，例如视频后处理。 |
| `i` | `engsrc` | — | `device` 表示设备计数器，`clients` 只涵盖可读取的 Linux DRM 客户端。 |
| `i` | `euact` | % | EU 执行指令的时间占比。 |
| `i` | `eustall` | % | EU 有任务却无法发射指令的时间占比，例如等待数据时。 |
| `i` | `euidle` | % | EU 没有任务可执行的时间占比。 |

### 显存和带宽 {#memory-and-bandwidth}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `m` | `used` | MiB | 已用显存。 |
| `m` | `total` | MiB | 驱动报告的显存总量。 |
| `i` | `free` | MiB | 剩余显存，即总量减去已用量。 |
| `m` | `vram` | % | 已用显存占总量的比例。 |
| `i` | `memrd` | MB/s | 每秒从显存读取的数据量。 |
| `i` | `memwr` | MB/s | 每秒写入显存的数据量。 |
| `i` | `membw` | % | 读写速率之和除以驱动报告的峰值带宽。需要已知峰值。 |

### 频率和散热 {#clocks-and-cooling}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | 当前 GPU 核心频率。 |
| `c` | `mclk` | MHz | 当前显存频率。 |
| `a` | `vclk` | MHz | 当前媒体引擎频率。 |
| `p` | `gtemp` | °C | GPU 温度，必要时使用全局温度传感器。 |
| `p` | `mtemp` | °C | 显存温度。 |
| `i` | `board` | °C | 板卡温度。 |
| `i` | `vrtemp` | °C | 稳压器温度。 |
| `f` | `rpm` | RPM | 转速最高的风扇每分钟的转数。 |
| `f` | `fan` | % | 驱动报告的最高风扇转速百分比。 |
| `v` | `throt` | 0/1 | 当前是否限制 GPU 频率。 |
| `i` | `reason` | — | 当前限制原因，例如功率、温度。可能同时存在多个原因。 |

### 功率和能耗 {#power-and-energy}

整卡读数可能包含 GPU 封装的能耗，两者相加可能导致重复计算。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `p` | `pwr` | W | 主要功率读数，优先采用整卡平均功率。 |
| `b` | `avgpwr` | W | 采样区间内的整卡平均功率。 |
| `b` | `instpwr` | W | 整卡瞬时功率。 |
| `b` | `energy` | mJ | 整卡累计能耗。相邻两次读数之差为区间能耗。 |
| `i` | `pkgpwr` | W | GPU 封装平均功率。 |
| `i` | `pkgmj` | mJ | GPU 封装累计能耗。 |
| `b` | `limit` | W | 配置的整卡功率上限。缺失时可采用短时功率上限。 |
| `i` | `burst` | W | 短时功率上限。 |
| `i` | `peak` | W | 峰值功率上限。 |
| `i` | `maxlim` | W | 整卡可配置的最高功率上限。 |
| `x` | `volt` | mV | GPU 核心电压。 |
| `x` | `memvolt` | mV | 显存电压。 |

### PCIe 和 Xe Link {#pcie-and-xe-link}

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `l` | `gen` | — | 当前协商的 PCIe 代际。 |
| `l` | `lanes` | — | 当前协商的 PCIe 通道数。 |
| `l` | `replays` | 次 | PCIe 累计重传次数。 |
| `t` | `rxpci` | MiB/s | GPU 通过 PCIe 接收数据的速率。 |
| `t` | `txpci` | MiB/s | GPU 通过 PCIe 发送数据的速率。 |
| `t` | `pcie` | GB/s | 双向 PCIe 总传输速率。 |
| `t` | `est` | 0/1 | PCIe 流量是否为估算值。Intel 直接计数器显示零。 |
| `x` | `cap` | GB/s | 当前协商链路的单向理论带宽。 |
| `x` | `link` | % | PCIe 较忙方向的速率占单向理论带宽的比例。 |
| `x` | `pcie_mode` | — | PCIe 计数器状态，包括权限错误。 |
| `i` | `xerx` | MB/s | 所有报告数据的 Xe Link 端口的接收速率之和。 |
| `i` | `xetx` | MB/s | 所有报告数据的 Xe Link 端口的发送速率之和。 |

### 错误和健康状态 {#errors-and-health}

在各个 [Level Zero 错误类别](https://github.com/oneapi-src/level-zero/blob/master/include/zes_api.h#L7979-L8001)中，`_cor` 表示可纠正错误，`_unc` 表示不可纠正错误。两者均为累计值。比较同一张卡相邻的两次采样，跳过计数器重置的区间。

| 组 | DMON | 单位 | 含义 |
| --- | --- | --- | --- |
| `q` | `health` | — | 驱动评估的设备健康状态，从正常到故障。 |
| `q` | `ecc_on` | 0/1 | 是否启用显存纠错（ECC）。 |
| `q` | `offline` | 页 | 已停用的显存页数。 |
| `e` | `ecc_cor`、`ecc_unc` | 次 | 显存错误。 |
| `q` | `reset_cor`、`reset_unc` | 次 | 驱动尝试重置引擎的次数。 |
| `q` | `prog_cor`、`prog_unc` | 次 | GPU 报告的编程错误。 |
| `q` | `drv_cor`、`drv_unc` | 次 | 底层驱动通信错误。 |
| `q` | `comp_cor`、`comp_unc` | 次 | 计算单元硬件错误。 |
| `q` | `noncomp_cor`、`noncomp_unc` | 次 | 固定功能硬件错误。 |
| `q` | `noncomp_tot` | 次 | 两类非计算错误计数均可用时的总和。 |
| `q` | `cache_cor`、`cache_unc` | 次 | 缓存错误。 |
| `q` | `cache_tot` | 次 | 两类缓存错误计数均可用时的总和。 |
| `q` | `disp_cor`、`disp_unc` | 次 | 显示子系统错误。 |
| `q` | `scale_cor`、`scale_unc` | 次 | Scale Fabric 互连错误。 |
| `q` | `l3fab_cor`、`l3fab_unc` | 次 | 三级缓存互连错误。 |
| `q` | `pcie_cor`、`pcie_unc` | 次 | PCIe 错误。 |
| `q` | `fabric_cor`、`fabric_unc` | 次 | 片上系统内的互连错误。 |
| `q` | `soc_cor`、`soc_unc` | 次 | 片上系统内部错误。 |

## 快照明细 {#snapshot-details}

使用 `ai-z --snapshot` 查看各引擎、端口和错误类别的明细。缺失字段会被省略。[Python API](../python-api.md) 通过 `engine_util_pct`、`xe_link_mbps` 和 `ras_errors` 提供相同的明细。

| 快照字段 | 含义 |
| --- | --- |
| `client_busy` | 可读取的 Intel DRM 客户端中，最繁忙引擎类别的利用率（%） |
| `engine_*` | 单个引擎或引擎组的利用率百分比。通过分块和引擎编号识别计数器。 |
| `xe_link_port_*_rx`、`xe_link_port_*_tx` | 各 Xe Link 端口的接收和发送速率，单位为 MB/s。 |
| `ras_*` | 按类别和严重程度划分的可靠性、可用性和可维护性错误计数。 |
| `source` | 采集来源。后缀 `+fdinfo` 表示引擎明细来自 Linux 客户端计数器。 |

AI-Z 在运行时加载 Level Zero Sysman。Linux 可通过 sysfs 和 hwmon 补充读数。规格信息见[硬件](../hardware.md#gpu-specifications)，仪表板指标 ID 见[自定义视图](../custom-views/index.md#gpu-board-sensors)。
