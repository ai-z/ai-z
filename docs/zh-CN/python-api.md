# Python API 参考

从 [ai-z 包](python.md#install-the-library)导入 `aiz`。以下属性提供数值读数和设备元数据。缺失的传感器读数可能为 `None`。零和 `False` 都可能是有效值。

## Metrics {#metrics}

`aiz.Metrics()` 集成多个采集器。先调用一次 `prime()` 初始化速率测量，至少等待一个采样间隔，再调用 `sample()` 获取字典。原生采集器按线程保存基线，同一线程的实例共享基线。

| 字典键 | 类型 | 指标 |
| --- | --- | --- |
| `cpu_pct` | 可选 float | CPU 总使用率（%） |
| `cpu_max_core_pct` | 可选 float | 最忙逻辑 CPU 的使用率（%） |
| `ram` | 可选 `RamUsage` | 系统内存 |
| `gpus` | `GpuTelemetry` 列表 | 各设备的传感器读数 |
| `disk_read_mbps`, `disk_write_mbps` | 可选 float | 磁盘读写速率（MB/s） |
| `network_rx_mbps`, `network_tx_mbps` | 可选 float | 网络收发速率（MB/s） |

## CPU、内存和 I/O {#cpu-ram-and-io}

| 函数 | 返回值 |
| --- | --- |
| `aiz.sample_cpu()` | 总使用率（0–100%）或 `None` |
| `aiz.sample_cpu_max_core()` | 最高单核使用率（0–100%）或 `None` |
| `aiz.sample_ram()` | 含 `used_gib`、`total_gib` 和 `used_pct` 的 `RamUsage`，或 `None` |
| `aiz.sample_disk_read()`, `aiz.sample_disk_write()` | 读取或写入速率（MB/s），或 `None` |
| `aiz.sample_network_rx()`, `aiz.sample_network_tx()` | 接收或发送速率（MB/s），或 `None` |

单独使用速率函数时，请先分别调用一次，建立各自的基线。内存读数为瞬时值。

## GPU 发现 {#gpu-discovery}

| 函数 | 返回值 |
| --- | --- |
| `aiz.gpu_count()` | 统一列表中的设备数 |
| `aiz.sample_gpu(index)` | 从零开始的 AI-Z 索引对应的 `GpuTelemetry`，或 `None` |
| `aiz.sample_all_gpus()` | `GpuTelemetry` 对象列表 |
| `aiz.enumerate_gpus()` | Linux DRM 提供的 `LinuxGpuDevice` 对象列表 |

统一列表先列 NVML 设备，再加入其余 Linux DRM 设备。对照列表时优先用 `pci_slot_name` 匹配。`LinuxGpuDevice` 包含 `index`、`name`、`vendor`、`driver`、`drm_card`、`sysfs_device_path` 和 `pci_slot_name`。`GpuVendor` 的成员为 `Nvidia`、`Amd`、`Intel` 和 `Unknown`。

## GpuTelemetry {#gputelemetry}

| 属性 | 含义 |
| --- | --- |
| `index`, `name`, `vendor`, `pci_slot_name` | 统一索引、设备标识和 PCI 地址 |
| `source`, `pstate` | 主要采集器和性能状态 |
| `util_pct`, `memory_activity_pct` | GPU 和内存控制器活动率（%） |
| `vram_used_gib`, `vram_total_gib` | 已用显存和显存总量（GiB） |
| `gpu_clock_mhz`, `mem_clock_mhz` | 图形和显存频率（MHz） |
| `temp_c`, `hotspot_c`, `memory_temp_c` | GPU、结点和显存温度（°C） |
| `power_watts`, `power_limit_watts`, `voltage_mv` | 功耗、功耗上限和电压 |
| `power_average_watts`, `power_instant_watts`, `energy_mj` | 平均和瞬时功耗（W）以及累计能耗（mJ） |
| `power_cap_ns`, `thermal_throttle_ns` | 功耗和温度限制策略的累计生效时长（纳秒） |
| `sw_thermal_slowdown_ns`, `hw_thermal_slowdown_ns`, `hw_power_brake_ns` | 软件和硬件热降频以及外部电源制动的累计时长（纳秒） |
| `jpeg_util_pct`, `ofa_util_pct`, `video_clock_mhz` | JPEG 和光流引擎利用率（百分比）以及视频时钟频率（MHz） |
| `pcie_replay_count`, `bar1_used_bytes`, `bar1_total_bytes` | 复位以来的 PCIe 重传次数以及 BAR1 占用量和总容量（字节） |
| `fan_rpm`, `fan_pct`, `throttled` | 风扇转速、占空比和降频标志 |
| `video_activity_pct`, `encoder_util_pct`, `decoder_util_pct` | 合并或独立的多媒体活动率 |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC、互连和DCLK 频率（MHz） |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC 和显存电压（mV） |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | 图形核心、SoC 和显存稳压器温度（°C） |
| `visible_vram_used_gib`, `visible_vram_total_gib` | CPU 可见的显存已用量和总量（GiB），属于显存的一部分 |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD 固件累计采样周期数，以及受 PROCHOT、封装功耗、芯片温度、稳压器温度或 HBM 温度限制的周期数 |
| `gtt_used_gib`, `gtt_total_gib` | 映射给 GPU 的系统内存（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | ECC 错误数 |
| `pcie_link_gen`, `pcie_link_width` | 协商的 PCIe 代际和通道数 |
| `pcie_rx_mbps`, `pcie_tx_mbps` | 分方向吞吐量（AI-Z MB/s） |
| `pcie_capacity_gbps`, `pcie_total_gbps` | 单向链路容量和实测双向总吞吐量（十进制 GB/s） |
| `pcie_estimated`, `pcie_status` | 估算标志和[计数器可用性](custom-views/index.md#pcie-readings) |

## HardwareInfo {#hardwareinfo}

`aiz.probe_hardware()` 和 `aiz.HardwareInfo.probe()` 返回硬件报告。用 `to_lines()` 显示或直接读取属性。

```python
import aiz

hw = aiz.probe_hardware()
print(hw.cpu_name, hw.cpu_logical_cores)
for line in hw.per_gpu_lines:
    print(line)
```

| 分组 | 属性 |
| --- | --- |
| 系统 | `os_pretty`, `kernel_version`, `ram_summary`, `npu_summary` |
| CPU | `cpu_name`, `cpu_physical_cores`, `cpu_logical_cores`, `cpu_cache_l1`, `cpu_cache_l2`, `cpu_cache_l3` |
| GPU | `gpu_name`, `gpu_driver`, `vram_summary`, `per_gpu_lines` |
| 运行时 | `cuda_version`, `nvml_version`, `rocm_version`, `opencl_version`, `vulkan_version` |

## 厂商专用函数 {#vendor-functions}

`aiz.nvml_gpu_count()` 和 `aiz.rocm_gpu_count()` 返回对应厂商的设备数，库不可用时返回 `None`。`aiz.nvml_read_gpu_name(index)` 返回名称或 `None`。`aiz.nvml_read_telemetry(index)` 返回 `NvmlTelemetry` 或 `None`。两个读取函数均使用 NVML 索引。

`NvmlTelemetry` 提供 `gpu_util_pct`、`mem_util_pct`、`mem_used_gib`、`mem_total_gib`、`power_watts`、`temp_c`、`pstate`、`encoder_util_pct`、`decoder_util_pct`、`gpu_clock_mhz` 和 `mem_clock_mhz`。这里的 `mem_util_pct` 表示显存活动率。容量占用率请用已用和总 GiB 数计算。

`NvmlTelemetry` 和 `GpuTelemetry` 均提供上表中的可选 NVIDIA 计数器。不支持的读数返回 `None`。累计计数器的解读方法见 [GPU 监控](cli.md#gpu-monitoring)。

绑定还提供包含 `value`、`unit` 和 `label` 的 `Sample`，以及带 Linux 传感器字段的 `LinuxGpuTelemetry`。统一 GPU 函数返回 `GpuTelemetry`。
