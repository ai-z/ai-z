# Linux 上的 AMD GPU

运行 `ai-z --snapshot` 查看当前驱动提供的传感器。交互式监控见 [DMON 指南](custom-views/index.md#gpu-board-sensors)。

## AI-Z 如何获取读数 {#how-ai-z-gets-a-reading}

AI-Z 枚举 Linux DRM 显卡并按 PCI 地址匹配 AMD 设备。混合系统上先列出 NVML 设备，再按卡序号列出其余 DRM 设备。跨次运行请用 PCI 地址识别显卡。

采集器优先尝试 [AMD SMI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/reference/amdsmi-cpp-api/functions.html)。旧版 ROCm SMI 可补充使用率、显存、功耗和温度。其余字段由 Linux `amdgpu` 的 sysfs、hwmon 和可识别的固件表补齐。来源字符串标明主要采集器，一次采样可合并多个来源。零是有效值。

运行 `ai-z dmon -s ubalhx -c 2 --csv` 可比较两次采样。功耗平均窗口取决于设备。时钟有多个实例时，AI-Z 使用首个可用读数。驱动仅提供各引擎的活动数据时，JPEG 和 VCN 分别取最忙引擎的利用率。视频综合活动与编码器和解码器的独立读数分开显示。

在提供固件周期计数的 GPU 上，将 `ppt` 的增量除以 `samples` 的增量，再乘以 100，即可得到受封装功耗限制的采样占比。请比较同一块 GPU 的数据，跳过计数器重置的区间，并确保 `samples` 的增量为正。每个周期的纳秒数不固定。各 GPU 仅报告驱动和固件支持的字段。

### 构建选项 {#build-options}

Linux 全新构建默认启用以下两个选项。在已有构建中启用时，请从仓库根目录执行以下命令。

```sh
cmake -S . -B build -DAI_Z_ENABLE_AMD_SMI=ON -DAI_Z_ENABLE_HIP=ON
cmake --build build --parallel 4 --config Release
```

- `AI_Z_ENABLE_AMD_SMI` 检查是否有兼容的 `amd_smi/amdsmi.h`。运行时会加载主版本匹配的 `libamd_smi.so`。
- `AI_Z_ENABLE_HIP` 即使在构建机没有 ROCm 开发头文件时也会加入 **ROCm** 测试列。主机传输使用 `libamdhip64.so`。算术、显存、解码、分层计算、量化 GEMV 和注意力测试还需要匹配的 `libhiprtc.so`。GEMM 和预填充使用 HIP 运行库目录下的 `librocblas.so`，无需 HIPRTC。

没有 ROCm 也能启动程序。HIP 加载器会检查绝对路径前缀 `ROCM_PATH`、系统库搜索路径和 `/opt/rocm/lib`。基准测试、Linux 监控和进程统计均可不装 AMD SMI 头文件。

## 进程 {#processes}

按 **F5** 或 **P** 列出当前用户可访问的自有进程。加宽终端可查看 GTT，即映射给 GPU 的系统内存。一个 PID 使用两块显卡时可能各占一行。AI-Z 从 `/proc/<pid>/fdinfo` 读取 [DRM 客户端统计](https://docs.kernel.org/gpu/drm-usage-stats.html)，每个客户端的重复描述符只算一次，优先采用驻留的 VRAM 和 GTT 字节数，其次才是分配量。共享内存可能计入多个客户端，因此进程总和可能与设备总量不同。

GPU 活动率需要两个有效样本。AI-Z 根据图形和计算引擎时间的变化及报告的引擎容量计算。因两者可能重叠，显示较忙的引擎。计数器缺失或重置时读数不可用。

## JSON 导出 {#json-export}

`--snapshot` 输出格式化字符串，省略不可用的读数。GPU 条目在可用时包含 `device_name`、`pci_slot` 和 `source`。

| 字段 | 含义 |
| --- | --- |
| `gpu_util`, `memory_activity` | GPU 和内存控制器活动率（%） |
| `vram_used`, `vram_total`, `vram_util` | 显存（GiB）及占用百分比。`mem_util` 保留原有占用率字段 |
| `gpu_clock`, `mem_clock`, `pstate` | 图形与显存频率（MHz）及报告的性能状态或策略 |
| `temp`, `hotspot_temp`, `memory_temp` | GPU、结点和显存温度（°C） |
| `power_draw`, `power_limit`, `voltage` | 功耗和当前功耗上限（W），图形电压（mV） |
| `fan_rpm`, `fan_speed` | 风扇转速（RPM）和 PWM 占空比（%） |
| `throttled` | 固件降频掩码是否非零。仅凭该标志无法判断过热 |
| `video_activity`, `encoder_util`, `decoder_util` | 视频总活动率及单独报告的各引擎活动率 |
| `soc_clock`, `fabric_clock`, `dclk` | SoC、互连和DCLK 频率（MHz） |
| `soc_voltage`, `mem_voltage` | SoC 和显存电压（mV） |
| `vr_gfx_temp`, `vr_soc_temp`, `vr_mem_temp` | 图形核心、SoC 和显存稳压器温度（°C） |
| `visible_vram_used`, `visible_vram_total` | CPU 可见的显存已用量和总量（GiB），属于显存的一部分 |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD 固件累计采样周期数，以及受 PROCHOT、封装功耗、芯片温度、稳压器温度或 HBM 温度限制的周期数 |
| `power_average`, `power_instant`, `energy` | 平均和瞬时功耗（W）以及累计能耗（mJ） |
| `jpeg_util`, `video_clock` | JPEG 引擎利用率（百分比）和视频 VCLK 频率（MHz） |
| `pcie_replay_count` | PCIe 累计重传次数 |
| `gtt_used`, `gtt_total` | 图形地址转换表（GTT）内存（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | 来自 AMD SMI 或可用的内存控制器 RAS 计数器的计数 |
| `pcie_gen`, `pcie_width`, `pcie_capacity` | 当前链路及单向理论带宽（GB/s） |
| `pcie_rx`, `pcie_tx`, `pcie_total`, `pcie_status` | 可用流量数据及限制，详见 [PCIe 指南](custom-views/index.md#pcie-readings) |

## Python 读数 {#python-readings}

`aiz.sample_gpu(index)` 和 `aiz.sample_all_gpus()` 返回数值，传感器不可用时为 `None`。零和 `False` 均有效。与按 DRM 卡顺序排列的 `aiz.enumerate_gpus()` 对照时，请按 `pci_slot_name` 匹配设备。统一采样器先列 NVML 设备。

| 其他传感器属性 | 单位或说明 |
| --- | --- |
| `gpu_clock_mhz`, `mem_clock_mhz` | 频率（MHz） |
| `memory_activity_pct` | 内存控制器活动率（%），独立于显存分配量 |
| `hotspot_c`, `memory_temp_c` | 结点和显存温度（°C） |
| `power_limit_watts`, `voltage_mv` | 当前功耗上限和图形电压 |
| `fan_rpm`, `fan_pct` | 风扇转速和 PWM 占空比 |
| `throttled` | 表示降频掩码是否非零的布尔值 |
| `video_activity_pct`, `encoder_util_pct`, `decoder_util_pct` | 多媒体总活动率及可用的独立引擎活动率 |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC、互连和DCLK 频率（MHz） |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC 和显存电压（mV） |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | 图形核心、SoC 和显存稳压器温度（°C） |
| `visible_vram_used_gib`, `visible_vram_total_gib` | CPU 可见的显存已用量和总量（GiB），属于显存的一部分 |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD 固件累计采样周期数，以及受 PROCHOT、封装功耗、芯片温度、稳压器温度或 HBM 温度限制的周期数 |
| `power_average_watts`, `power_instant_watts`, `energy_mj` | 平均和瞬时功耗（W）以及累计能耗（mJ） |
| `jpeg_util_pct`, `video_clock_mhz` | JPEG 引擎利用率（百分比）和视频 VCLK 频率（MHz） |
| `pcie_replay_count` | PCIe 累计重传次数 |
| `gtt_used_gib`, `gtt_total_gib` | 映射给 GPU 的系统内存（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | 设备或内存控制器错误数 |
| `pcie_link_gen`, `pcie_link_width`, `pcie_capacity_gbps` | 协商的链路和各方向理论带宽（十进制 GB/s） |
| `pcie_rx_mbps`, `pcie_tx_mbps` | 单向速率，单位为 MiB/s（每秒 1,048,576 字节） |
| `pcie_total_gbps`, `pcie_estimated`, `pcie_status` | 双向总量（十进制 GB/s）、估算标志及计数器可用性 |

部分 Linux 驱动会在读取 `pcie_bw` 时统计数据包，单次采样每块 GPU 可能耗时约一秒。

## ROCm 基准测试 {#rocm-benchmarks}

按 **F3** 选择 **ROCm** 列，或运行 `ai-z --bench-report`。该列使用 AMD HIP 运行时。详情行和导出报告中标为 **ROCm HIP**。

若仅显示 Vulkan，按 **D** 并选中不可用单元格查看原因。用 `rocminfo` 确认当前用户能访问该卡，并检查 `HIP_VISIBLE_DEVICES` 和 `ROCR_VISIBLE_DEVICES` 是否包含它。AI-Z 要求 PCI 地址唯一匹配。旧包在构建机缺少 ROCm 头文件时可能省略整个 HIP 列。从源码构建后请用 `./build/ai-z` 启动新程序。

OpenCL 单独成列。Linux 构建可用 ROCm 的 OpenCL 头文件。系统 OpenCL 加载器找不到平台时，AI-Z 还会在 ROCm 库目录及其 `opencl` 子目录查找 AMD 独立库 `libamdocl64.so`。显式选择的 ICD 优先。

主机传输测试双向复制页锁定内存，并核对返回的字节。RX 为主机到 GPU，TX 为 GPU 到主机。即使 Radeon AI PRO R9700 不提供实时 PCIe 流量计数器也可运行。测试会产生流量，可能与其他负载竞争。

VRAM Read、Write 和 Copy 优先在 GPU 上使用 256 MiB 缓冲区。如果无法分配整组缓冲区，HIP 将缩至 128 MiB 重试。Read 和 Write 各计一遍数据，Copy 计入从一个缓冲区读取和向另一个写入的字节。AI-Z 用 HIP 事件计时，运行后检查样本值。

FP16、FP32 和 FP64 测量融合乘加吞吐量。INT4 和 INT8 使用打包有符号点积。编译器无法生成打包指令时，回退到解包各分量的实现，并标星号。乘法和加法分开计数。微基准测试排除编译和预热，验证计算结果。实测内核吞吐量可能不同于矩阵硬件峰值或模型推理速度。

在测试构建中运行 `AI_Z_TEST_HIP=1 ctest --test-dir build -C Release --output-on-failure`，可对可见 AMD GPU 做 HIP 检查。常规测试使用模拟传感器数据，无需 GPU。
