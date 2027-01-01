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
| `disk_read_mbps`, `disk_write_mbps` | 可选 float | 磁盘读写速率（MiB/s） |
| `network_rx_mbps`, `network_tx_mbps` | 可选 float | 网络收发速率（MiB/s） |

返回类型为 `MetricsSample`。从 0.5.1 开始，`aiz.snapshot()` 采集新样本并返回相同的键。`aiz.to_dict(value)` 转换已有样本或单条记录，无需再次采样。两者都返回兼容 JSON 的字典，保留数值，厂商名用 `Nvidia` 等字符串表示，缺失值或非有限值用 `None` 表示。CLI 的 `--snapshot` 采用独立的显示格式。

## 基准测试 {#benchmarks}

```text
aiz.list_benchmarks(*, device=None, gpu=None, backend=None, metrics=None, category="basic")
aiz.benchmark(*, device=None, gpu=None, backend=None, metrics=None,
              category="basic", progress=None, report_path=None)
```

`list_benchmarks` 返回由 `BenchmarkInfo` 字典组成的列表。它检查驱动程序和运行时是否可用，不执行测试负载。`benchmark` 返回由 `BenchmarkResult` 字典组成的列表。它依次运行可用的测试，在原生代码中检测设备和测量性能时释放 GIL。默认运行基础测试，系统负载可能很高。参见 [Python 示例](python.md#run-benchmarks)。

| 筛选条件 | 可用值 |
| --- | --- |
| `device` | `"cpu"` 或 `"gpu"` |
| `gpu` | 从 0 开始的 AI-Z GPU 索引。指定后自动设置 `device="gpu"`。 |
| `backend` | `CPU`、`CUDA`、`ROCm`（别名 `hip`）、`OpenCL`、`Vulkan` 或 `oneAPI` |
| `category` | 选择一个[测试类别](benchmarks.md#choose-a-category)，默认为 `basic`。可选值包括 `basic`、`inference`、`memory`、`projections`、`streaming`、`attention`、`blocks`。 |
| `metrics` | 非空名称序列。在基础测试中，CPU 支持 `memory` 和 `matmul`（ONNX Runtime）。GPU 测试取决于后端，包括 `pcie`、`vram_read`、`vram_write`、`vram_copy`、`fp16`、`fp32`、`fp64`、`int8`、`int4`、`gemm_fp16`、`gemm_bf16`、`gemm_int8`。 |

名称不区分大小写，所有筛选条件同时生效。名称无效或将 `gpu` 与 `device="cpu"` 一起使用会引发 `ValueError`。有效条件没有匹配项时返回 `[]`。

每项包含 `device`（如 `GPU 0`）、硬件名称 `name`、`backend`、后端版本 `version`（如已知）、`category`、`metric`、`unit`、`available` 和 `error`。测试结果还包括 `success`、数值 `value`、`tx_gbps`、`emulated`、`workload` 和文本摘要 `summary`。速率单位为 GB/s、GFLOPS 或 GOPS。对于 PCIe，`value` 为接收速率，`tx_gbps` 为发送速率，单位均为 GB/s。其他测试的 `tx_gbps` 为 `None`。比较结果时应确保测试负载一致。测试不可用或失败时返回 `success=False`、`value=None` 和错误信息，后续测试仍会运行。

可选回调 `progress(current, total, device, metric, backend)` 在处理每个选中项前执行，计数从 1 开始，包含不可用的测试。回调抛出异常可停止运行。将 `report_path` 设为新文件路径，即可把选中的结果保存为 HTML，无需重复测试。路径已存在时会引发 `FileExistsError`。

用 `aiz.list_benchmarks(category="streaming")` 返回的 `metric` 键筛选传输测试。属于其他类别的指标不会匹配。矩阵投影的 `value` 是 M = 1 时的速率，上传测试则取实测最快配置的速率。`summary` 包含所有参数组合的结果。

## CPU、内存和 I/O {#cpu-ram-and-io}

| 函数 | 返回值 |
| --- | --- |
| `aiz.sample_cpu()` | 总使用率（0–100%）或 `None` |
| `aiz.sample_cpu_max_core()` | 最高单核使用率（0–100%）或 `None` |
| `aiz.sample_cpu_cores()` | 以逻辑 CPU 序号为键、忙碌百分比为值的字典。各核心首次采样为 `None`，基线与 `sample_cpu_max_core()` 相互独立。 |
| `aiz.sample_cpu_temperatures()` | 可用的 CPU 封装温度（°C），无数据时返回空列表 |
| `aiz.sample_ram()` | 含 `used_gib`、`total_gib` 和 `used_pct` 的 `RamUsage`，或 `None` |
| `aiz.sample_disk_read()`, `aiz.sample_disk_write()` | 读取或写入速率（MiB/s），或 `None` |
| `aiz.sample_network_rx()`, `aiz.sample_network_tx()` | 接收或发送速率（MiB/s），或 `None` |

使用单独的 I/O 函数时，请间隔一段时间调用同一函数两次。首次调用会建立基线并返回 `None`。这些函数的基线与 `Metrics.sample()` 相互独立。为保持兼容，磁盘、网络和 PCIe 单向速率沿用 `_mbps` 后缀，单位为 MiB/s（每秒 1,048,576 字节）。内存用量是瞬时值。

## GPU 发现 {#gpu-discovery}

| 函数 | 返回值 |
| --- | --- |
| `aiz.gpu_count()` | 统一列表中的设备数 |
| `aiz.sample_gpu(index)` | 从零开始的 AI-Z 索引对应的 `GpuTelemetry`，或 `None` |
| `aiz.sample_all_gpus()` | `GpuTelemetry` 对象列表 |
| `aiz.enumerate_gpus()` | Linux DRM 提供的 `LinuxGpuDevice` 对象列表 |

统一列表先列 NVML 设备，再加入其余 Linux DRM 设备。对照列表时优先用 `pci_slot_name` 匹配。`LinuxGpuDevice` 包含 `index`、`name`、`vendor`、`driver`、`drm_card`、`sysfs_device_path` 和 `pci_slot_name`。`GpuVendor` 的成员为 `Nvidia`、`Amd`、`Intel` 和 `Unknown`。

## 采样会话 {#sampling-sessions}

`aiz.GpuSampler().sample()` 按统一序号返回 `GpuTelemetry` 对象列表。重复使用同一个采集器计算区间指标，硬件变动后请重新创建。将其传给 `aiz.Metrics(gpu_sampler=sampler)` 可让 `prime()` 同时采集 GPU 基线。默认的 `Metrics()` 每次仍调用 `sample_all_gpus()`。`aiz.dmon(interval=1.0, count=None)` 自行创建采集器，立即开始，每轮返回一个列表。间隔以秒为单位，必须为正数。轮数为正整数，省略则持续采样。

`aiz.ProcessSampler().sample(limit=None)` 按 CPU 使用率降序返回当前用户的进程。复用采集器可计算进程占全部核心的 CPU 比例。首次采样为零。非负的 `limit` 限制返回行数。每条 `ProcessInfo` 包含 `pid`、`name`、`cmdline`、`cpu_pct`、`ram_bytes` 和 `gpus`。当 NVML 或 AMD DRM 提供数据时，每条 `ProcessGpuUsage` 包含 `index`、`util_pct`、`vram_used_gib` 和 `gtt_used_gib`。命令行可能包含敏感参数，只有显式调用时才会采集进程。

`aiz.InferenceSampler().sample(metrics="", *, slots="", timestamp=None)` 解析 vLLM、Radiance 或 llama.cpp 的 Prometheus `/metrics` 文本和可选的 llama.cpp `/slots` JSON。响应正文由应用提供。每台服务器使用独立的采集器。实时采样时省略 `timestamp`。重放时传入以秒为单位、有限且严格递增的时间戳。在实时采样与重放之间切换会重置速率基线。如果时间戳无效，或将 `slots` 与 vLLM 或 Radiance 指标一起传入，采集器会抛出 `ValueError` 并保留上一次样本。无法识别的输入返回 `None`。响应缺失或计数器重置会中断相应的速率基线。

`InferenceTelemetry` 提供 `engine`、`source`、实时速率 `generation_tps` 和 `prompt_tps`，以及已完成任务的 `last_generation_tps` 和 `last_prompt_tps`，单位为 token/秒。请求计数包括 `active`、`queued`、`requests` 和 `preemptions`。token 计数包括 `prompt_tokens`、`output_tokens`、`context_used` 和 `context_size`。缓存和解码字段有 `kv_pct`、`kv_type`、`kv_max_tokens`、`kv_max_gib`、`prefix_hit_pct` 和 `draft_accepted_pct`。`ttft_ms` 表示上一采样区间的首 token 延迟。`mean_first_ms`、`mean_token_ms`、`mean_queue_ms` 和 `mean_request_ms` 为累计平均值。

## GpuTelemetry {#gputelemetry}

| 属性 | 含义 |
| --- | --- |
| `index`, `name`, `vendor`, `pci_slot_name` | 统一索引、设备标识和 PCI 地址 |
| `source`, `pstate` | 主要采集器和性能状态 |
| `util_pct`, `memory_activity_pct` | GPU 和内存控制器活动率（%） |
| `sm_active_pct` | 支持该功能的 NVIDIA GPU 在连续采样后的 SM 活动率（%） |
| `vram_used_gib`, `vram_total_gib` | 已用显存和显存总量（GiB） |
| `vram_util_pct` | 已用显存占总显存的百分比 |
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
| `client_busy_pct` | 可读取的 Intel DRM 客户端中，最繁忙引擎类别的利用率（%） |
| `compute_util_pct`, `render_util_pct`, `copy_util_pct`, `media_enhancement_util_pct`, `three_d_util_pct` | 各类中最繁忙的引擎或引擎组活动率（%） |
| `eu_active_pct`, `eu_stall_pct`, `eu_idle_pct` | 启用性能分析时的 EU 活动、停顿和空闲时间占比（%） |
| `memory_bandwidth_pct` | 读写带宽总和占峰值的百分比 |
| `memory_read_mbps`, `memory_write_mbps`, `xe_link_rx_mbps`, `xe_link_tx_mbps` | 显存和 Xe Link 吞吐量（MB/s） |
| `board_temp_c`, `regulator_temp_c` | 板卡和稳压器温度（°C） |
| `package_power_watts`, `package_energy_mj` | GPU 封装功耗（W）和累计能耗（mJ） |
| `power_burst_watts`, `power_peak_watts` | 突发和峰值功率限制（W） |
| `power_max_limit_watts` | 可配置的整卡功率上限最大值（W） |
| `vram_free_gib` | 可用显存（GiB） |
| `throttle_reason` | 报告的 GPU 降频原因 |
| `engine_util_pct`, `xe_link_mbps`, `ras_errors` | 引擎活动率（%）、各端口速率（MB/s）和 RAS 错误数（整数）的字典。不可用的计数器没有对应的键。 |
| `engine_source` | DRM 客户端活动为 `clients`，设备计数器为 `device`，无数据为 `None` |
| `offline_memory_pages`, `ecc_enabled`, `device_health` | 离线显存页数、当前 ECC 模式和设备健康状态 |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC、互连和DCLK 频率（MHz） |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC 和显存电压（mV） |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | 图形核心、SoC 和显存稳压器温度（°C） |
| `visible_vram_used_gib`, `visible_vram_total_gib` | CPU 可见的显存已用量和总量（GiB），属于显存的一部分 |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD 固件累计采样周期数，以及受 PROCHOT、封装功耗、芯片温度、稳压器温度或 HBM 温度限制的周期数 |
| `gtt_used_gib`, `gtt_total_gib` | 映射给 GPU 的系统内存（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | ECC 错误数 |
| `pcie_link_gen`, `pcie_link_width` | 协商的 PCIe 代际和通道数 |
| `pcie_rx_mbps`, `pcie_tx_mbps` | 分方向吞吐量（MiB/s） |
| `pcie_permission_denied`, `pcie_link_note` | 流量访问被拒绝的标志和链路数据不可用时的诊断文本 |
| `pcie_capacity_gbps`, `pcie_total_gbps` | 单向链路容量和实测双向总吞吐量（十进制 GB/s） |
| `pcie_estimated`, `pcie_status` | 估算标志和[计数器可用性](custom-views/index.md#pcie-readings) |
| `pcie_load_pct`, `pcie_load_estimated` | 较忙方向的负载（%）和估算标志。只有双向合计值时给出估算下限。 |

如需使用 [Intel EU 性能分析](cli.md#gpu-monitoring)，请在启动 Python 前设置 `ZET_ENABLE_METRICS=1`。AI-Z 直接读取 Level Zero 指标流。无法获取的时间占比为 `None`。Python 绑定不会修改进程环境，也不使用 CLI 中的 `intelEuProfiling` 设置。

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
| 系统 | `os_pretty`, `kernel_version`, `ram_summary`, `npu_summary`, `per_nic_lines`, `per_disk_lines`, `per_npu_lines` |
| CPU | `cpu_name`, `cpu_physical_cores`, `cpu_logical_cores`, `cpu_cache_l1`, `cpu_cache_l2`, `cpu_cache_l3`, `cpu_instructions` |
| GPU | `gpu_name`, `gpu_driver`, `vram_summary`, `per_gpu_lines` |
| 运行时 | `cuda_version`, `nvml_version`, `rocm_version`, `opencl_version`, `vulkan_version` |

## 厂商专用函数 {#vendor-functions}

`aiz.nvml_gpu_count()` 和 `aiz.rocm_gpu_count()` 返回对应厂商的设备数，库不可用时返回 `None`。`aiz.nvml_read_gpu_name(index)` 返回名称或 `None`。`aiz.nvml_read_telemetry(index)` 返回 `NvmlTelemetry` 或 `None`。两个读取函数均使用 NVML 索引。

`NvmlTelemetry` 提供 `gpu_util_pct`、`mem_util_pct`、`mem_used_gib`、`mem_total_gib`、`power_watts`、`temp_c`、`pstate`、`encoder_util_pct`、`decoder_util_pct`、`gpu_clock_mhz` 和 `mem_clock_mhz`。这里的 `mem_util_pct` 表示显存活动率。容量占用率请用已用和总 GiB 数计算。

可选的 NVML 规格包括由主次版本号组成的 `compute_capability`、`multiprocessor_count`、`mem_transfer_rate_mts`、`mem_bus_width_bits`、`max_mem_bandwidth_gbps`（GB/s）和 `max_power_limit_watts`。

`NvmlTelemetry` 和 `GpuTelemetry` 均提供上表中的可选 NVIDIA 计数器。不支持的读数返回 `None`。累计计数器的解读方法见 [GPU 监控](cli.md#gpu-monitoring)。

绑定还提供包含 `value`、`unit` 和 `label` 的 `Sample`，以及带 Linux 传感器字段的 `LinuxGpuTelemetry`。统一 GPU 函数返回 `GpuTelemetry`。
