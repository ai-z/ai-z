# Python API reference

Import `aiz` from the [ai-z package](python.md#install-the-library). The properties below expose numeric readings and device metadata. Missing sensor values may be `None`. A zero or `False` can be a valid observation.

## Metrics

`aiz.Metrics()` groups the collectors. Call `prime()` once to initialize rate measurements, wait at least one sampling interval, then call `sample()` for a dictionary. Native collectors keep a baseline per thread, shared across instances on that thread.

| Dictionary key | Type | Reading |
| --- | --- | --- |
| `cpu_pct` | Optional float | Overall CPU utilization in percent |
| `cpu_max_core_pct` | Optional float | Busiest logical CPU in percent |
| `ram` | Optional `RamUsage` | System memory |
| `gpus` | List of `GpuTelemetry` | Per-device sensor readings |
| `disk_read_mbps`, `disk_write_mbps` | Optional float | Disk read and write rates in MB/s |
| `network_rx_mbps`, `network_tx_mbps` | Optional float | Network receive and transmit rates in MB/s |

## CPU, RAM and I/O

| Function | Returns |
| --- | --- |
| `aiz.sample_cpu()` | Overall utilization, 0–100%, or `None` |
| `aiz.sample_cpu_max_core()` | Highest single-core utilization, 0–100%, or `None` |
| `aiz.sample_ram()` | `RamUsage` with `used_gib`, `total_gib` and `used_pct`, or `None` |
| `aiz.sample_disk_read()`, `aiz.sample_disk_write()` | Read or write rate in MB/s, or `None` |
| `aiz.sample_network_rx()`, `aiz.sample_network_tx()` | Receive or transmit rate in MB/s, or `None` |

For individual rate functions, call each function once to establish its own baseline. RAM is an instantaneous reading.

## GPU discovery

| Function | Returns |
| --- | --- |
| `aiz.gpu_count()` | Number of devices in the unified inventory |
| `aiz.sample_gpu(index)` | `GpuTelemetry` for a zero-based AI-Z index, or `None` |
| `aiz.sample_all_gpus()` | List of `GpuTelemetry` objects |
| `aiz.enumerate_gpus()` | List of `LinuxGpuDevice` objects from Linux DRM |

The unified inventory puts NVML devices first and adds remaining Linux DRM devices. Match by `pci_slot_name` where available when comparing inventories. A `LinuxGpuDevice` has `index`, `name`, `vendor`, `driver`, `drm_card`, `sysfs_device_path` and `pci_slot_name`. The `GpuVendor` members are `Nvidia`, `Amd`, `Intel` and `Unknown`.

## GpuTelemetry

| Attributes | Meaning |
| --- | --- |
| `index`, `name`, `vendor`, `pci_slot_name` | Unified index, device identity and PCI address |
| `source`, `pstate` | Primary collector and performance state |
| `util_pct`, `memory_activity_pct` | GPU activity and memory controller activity, in percent |
| `vram_used_gib`, `vram_total_gib` | Occupied and total video memory, in GiB |
| `gpu_clock_mhz`, `mem_clock_mhz` | Graphics and memory clocks, in MHz |
| `temp_c`, `hotspot_c`, `memory_temp_c` | GPU, junction and memory temperatures, in °C |
| `power_watts`, `power_limit_watts`, `voltage_mv` | Power draw, power limit and voltage |
| `power_average_watts`, `power_instant_watts`, `energy_mj` | Average and instantaneous power in W, cumulative energy in mJ |
| `power_cap_ns`, `thermal_throttle_ns` | Cumulative power and thermal policy times in nanoseconds |
| `sw_thermal_slowdown_ns`, `hw_thermal_slowdown_ns`, `hw_power_brake_ns` | Cumulative software and hardware thermal slowdown and external power brake times in nanoseconds |
| `jpeg_util_pct`, `ofa_util_pct`, `video_clock_mhz` | JPEG and optical flow engine activity in percent, video clock in MHz |
| `pcie_replay_count`, `bar1_used_bytes`, `bar1_total_bytes` | PCIe replays since reset and BAR1 usage and capacity in bytes |
| `fan_rpm`, `fan_pct`, `throttled` | Fan speed, duty percentage and throttle flag |
| `video_activity_pct`, `encoder_util_pct`, `decoder_util_pct` | Combined or separate multimedia activity |
| `compute_util_pct`, `render_util_pct`, `copy_util_pct`, `media_enhancement_util_pct`, `three_d_util_pct` | Busiest reported engine or group in each class (%) |
| `eu_active_pct`, `eu_stall_pct`, `eu_idle_pct` | EU activity, stall and idle time (%) with profiling enabled |
| `memory_bandwidth_pct` | Read and write bandwidth as a percentage of peak |
| `memory_read_mbps`, `memory_write_mbps`, `xe_link_rx_mbps`, `xe_link_tx_mbps` | Memory and Xe Link throughput in MB/s |
| `board_temp_c`, `regulator_temp_c` | Board and voltage regulator temperatures in °C |
| `package_power_watts`, `package_energy_mj` | GPU package power in W and cumulative energy in mJ |
| `power_burst_watts`, `power_peak_watts` | Burst and peak power limits in W |
| `power_max_limit_watts` | Maximum configurable card power limit in W |
| `vram_free_gib` | Free video memory in GiB |
| `throttle_reason` | Reported GPU frequency limits |
| `engine_util_pct`, `xe_link_mbps`, `ras_errors` | Dictionaries of engine activity (%), per-port rates (MB/s) and integer RAS counts. Missing counters have no key. |
| `offline_memory_pages`, `ecc_enabled`, `device_health` | Offline memory page count, current ECC mode and device health |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC, fabric and DCLK frequencies in MHz |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC and memory voltages in mV |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | Voltage regulator temperatures for graphics, SoC and memory in °C |
| `visible_vram_used_gib`, `visible_vram_total_gib` | Used and total CPU-visible VRAM in GiB, a subset of VRAM |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | Cumulative AMD firmware sample count and cycles limited by PROCHOT, package power, socket, regulator or HBM temperature |
| `gtt_used_gib`, `gtt_total_gib` | GPU-mapped system memory, in GiB |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | ECC error counts |
| `pcie_link_gen`, `pcie_link_width` | Negotiated PCIe generation and lane count |
| `pcie_rx_mbps`, `pcie_tx_mbps` | Directional throughput in AI-Z MB/s |
| `pcie_capacity_gbps`, `pcie_total_gbps` | Link capacity per direction and measured combined throughput, in decimal GB/s |
| `pcie_estimated`, `pcie_status` | Estimate flag and [counter availability](custom-views/index.md#pcie-readings) |

Set `ZET_ENABLE_METRICS=1` before starting Python for [Intel EU profiling](cli.md#gpu-monitoring). AI-Z reads the Level Zero metrics stream directly. Unavailable percentages are `None`. The Python bindings leave your process environment unchanged and ignore the CLI’s `intelEuProfiling` setting.

## HardwareInfo

`aiz.probe_hardware()` and `aiz.HardwareInfo.probe()` return a hardware report. Use `to_lines()` for display or read the attributes directly.

```python
import aiz

hw = aiz.probe_hardware()
print(hw.cpu_name, hw.cpu_logical_cores)
for line in hw.per_gpu_lines:
    print(line)
```

| Group | Attributes |
| --- | --- |
| System | `os_pretty`, `kernel_version`, `ram_summary`, `npu_summary` |
| CPU | `cpu_name`, `cpu_physical_cores`, `cpu_logical_cores`, `cpu_cache_l1`, `cpu_cache_l2`, `cpu_cache_l3` |
| GPU | `gpu_name`, `gpu_driver`, `vram_summary`, `per_gpu_lines` |
| Runtimes | `cuda_version`, `nvml_version`, `rocm_version`, `opencl_version`, `vulkan_version` |

## Vendor functions

`aiz.nvml_gpu_count()` and `aiz.rocm_gpu_count()` return a vendor-specific device count or `None` when the library is unavailable. `aiz.nvml_read_gpu_name(index)` returns a name or `None`. `aiz.nvml_read_telemetry(index)` returns `NvmlTelemetry` or `None`. Use an NVML index for both read functions.

`NvmlTelemetry` exposes `gpu_util_pct`, `mem_util_pct`, `mem_used_gib`, `mem_total_gib`, `power_watts`, `temp_c`, `pstate`, `encoder_util_pct`, `decoder_util_pct`, `gpu_clock_mhz` and `mem_clock_mhz`. Here `mem_util_pct` describes memory activity. Compute occupancy from used and total GiB.

Both `NvmlTelemetry` and `GpuTelemetry` expose the optional NVIDIA counters listed above. Unsupported readings return `None`. See [GPU monitoring](cli.md#gpu-monitoring) for interpreting cumulative counters.

The bindings also expose `Sample` with `value`, `unit` and `label`, and `LinuxGpuTelemetry` with Linux sensor fields. The unified GPU functions return `GpuTelemetry`.
