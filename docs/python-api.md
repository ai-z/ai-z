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
| `disk_read_mbps`, `disk_write_mbps` | Optional float | Disk read and write rates in MiB/s |
| `network_rx_mbps`, `network_tx_mbps` | Optional float | Network receive and transmit rates in MiB/s |

The return type is `MetricsSample`. In 0.5.1, `aiz.snapshot()` takes a fresh sample with the same keys. `aiz.to_dict(value)` converts an existing sample or individual record without polling. Both return JSON-compatible dictionaries with numeric values, vendor names such as `Nvidia` and `None` for missing or nonfinite readings. The CLI’s `--snapshot` uses a separate display format.

## Benchmarks

```text
aiz.list_benchmarks(*, device=None, gpu=None, backend=None, metrics=None, category="basic")
aiz.benchmark(*, device=None, gpu=None, backend=None, metrics=None,
              category="basic", progress=None, report_path=None)
```

`list_benchmarks` returns a list of `BenchmarkInfo` dictionaries. It checks driver and runtime availability without running workloads. `benchmark` returns a list of `BenchmarkResult` dictionaries. It runs available tests sequentially and releases the GIL during native discovery and measurement. With no filters it runs the basic suite, which can put heavy load on the system. See the [Python example](python.md#run-benchmarks).

| Filter | Accepted values |
| --- | --- |
| `device` | `"cpu"` or `"gpu"` |
| `gpu` | Zero-based AI-Z GPU index. Implies `device="gpu"`. |
| `backend` | `CPU`, `CUDA`, `ROCm` (alias `hip`), `OpenCL`, `Vulkan` or `oneAPI` |
| `category` | Choose one [suite](benchmarks.md#choose-a-category). The default is `basic`. Options include `basic`, `inference`, `memory`, `projections`, `streaming`, `attention`, `blocks`. |
| `metrics` | Nonempty sequence of names. In the basic suite, the CPU supports `memory` and `matmul` (ONNX Runtime). GPU tests depend on the backend and include `pcie`, `vram_read`, `vram_write`, `vram_copy`, `fp16`, `fp32`, `fp64`, `int8`, `int4`, `gemm_fp16`, `gemm_bf16`, `gemm_int8`. |

Names ignore case. All filters apply together. Invalid names and combining `gpu` with `device="cpu"` raise `ValueError`. A valid selection with no matches returns `[]`.

Each entry includes `device` (such as `GPU 0`), hardware `name`, `backend`, backend `version` if known, `category`, `metric`, `unit`, `available` and `error`. Results add `success`, numeric `value`, `tx_gbps`, `emulated`, `workload` and a text `summary`. Rates use GB/s, GFLOPS or GOPS. For PCIe, `value` is RX and `tx_gbps` is TX in GB/s. For other tests, `tx_gbps` is `None`. Compare results with matching workloads. Unavailable and failed tests return `success=False`, `value=None` and an error message. Later tests still run.

The optional callback `progress(current, total, device, metric, backend)` runs before each selected entry, starting at 1 and including unavailable tests. Raising an exception stops the run. Pass a new file path as `report_path` to save the selected results as HTML without repeating the tests. An existing path raises `FileExistsError`.

Use the `metric` keys returned by `aiz.list_benchmarks(category="streaming")` to narrow a streaming run. Metrics from other categories give no matches. For projection sweeps, `value` is the rate at M = 1. For upload sweeps, it is the rate of the fastest tested configuration. The `summary` includes the entire sweep.

## CPU, RAM and I/O

| Function | Returns |
| --- | --- |
| `aiz.sample_cpu()` | Overall utilization, 0–100%, or `None` |
| `aiz.sample_cpu_max_core()` | Highest single-core utilization, 0–100%, or `None` |
| `aiz.sample_cpu_cores()` | A dictionary mapping logical CPU indices to busy percentages. Each core starts at `None` and uses a separate baseline from `sample_cpu_max_core()`. |
| `aiz.sample_cpu_temperatures()` | Available CPU package temperatures in °C, or an empty list |
| `aiz.sample_ram()` | `RamUsage` with `used_gib`, `total_gib` and `used_pct`, or `None` |
| `aiz.sample_disk_read()`, `aiz.sample_disk_write()` | Read or write rate in MiB/s, or `None` |
| `aiz.sample_network_rx()`, `aiz.sample_network_tx()` | Receive or transmit rate in MiB/s, or `None` |

Call each individual I/O function twice with an interval between calls. The first call establishes its own baseline and returns `None`. The I/O functions use separate baselines from `Metrics.sample()`. The `_mbps` names for disk, network and directional PCIe rates are retained for compatibility. Their unit is MiB/s (1,048,576 bytes per second). RAM is instantaneous.

## GPU discovery

| Function | Returns |
| --- | --- |
| `aiz.gpu_count()` | Number of devices in the unified inventory |
| `aiz.sample_gpu(index)` | `GpuTelemetry` for a zero-based AI-Z index, or `None` |
| `aiz.sample_all_gpus()` | List of `GpuTelemetry` objects |
| `aiz.enumerate_gpus()` | List of `LinuxGpuDevice` objects from Linux DRM |

The unified inventory puts NVML devices first and adds remaining Linux DRM devices. Match by `pci_slot_name` where available when comparing inventories. A `LinuxGpuDevice` has `index`, `name`, `vendor`, `driver`, `drm_card`, `sysfs_device_path` and `pci_slot_name`. The `GpuVendor` members are `Nvidia`, `Amd`, `Intel` and `Unknown`.

## Sampling sessions

`aiz.GpuSampler().sample()` returns a list of `GpuTelemetry` objects in unified index order. Reuse the sampler across polls for interval counters. Create a new one after hardware changes. Pass it to `aiz.Metrics(gpu_sampler=sampler)` to include GPUs in `prime()`. The default `Metrics()` still calls `sample_all_gpus()` for each sample. `aiz.dmon(interval=1.0, count=None)` creates its own sampler and yields a list each round, starting immediately. Use a positive interval in seconds and a positive round count, or omit the count to stream indefinitely.

`aiz.ProcessSampler().sample(limit=None)` returns the current user’s processes in descending CPU order. Reuse the sampler to measure CPU share across all cores. The first poll reports zero. A nonnegative `limit` caps the number of rows. Each `ProcessInfo` has `pid`, `name`, `cmdline`, `cpu_pct`, `ram_bytes` and `gpus`. Where NVML or AMD DRM supplies data, each `ProcessGpuUsage` has `index`, `util_pct`, `vram_used_gib` and `gtt_used_gib`. Command lines can contain sensitive arguments. Process rows are always opt-in.

`aiz.InferenceSampler().sample(metrics="", *, slots="", timestamp=None)` parses Prometheus `/metrics` text from vLLM, Radiance or llama.cpp and optional llama.cpp `/slots` JSON. Your application supplies the response bodies. Use one sampler per server. Omit `timestamp` for live data. For replay, pass finite, strictly increasing timestamps in seconds. Switching between live data and replay resets the rate baselines. Invalid timestamps and attempts to combine `slots` with vLLM or Radiance metrics raise `ValueError` and leave the previous sample intact. Unrecognized input returns `None`. A missing response or counter reset breaks the corresponding rate baseline.

`InferenceTelemetry` reports `engine`, `source`, live `generation_tps` and `prompt_tps`, and completed `last_generation_tps` and `last_prompt_tps` in tokens/s. Request counts include `active`, `queued`, `requests` and `preemptions`. Token counts include `prompt_tokens`, `output_tokens`, `context_used` and `context_size`. Cache and decoding fields are `kv_pct`, `kv_type`, `kv_max_tokens`, `kv_max_gib`, `prefix_hit_pct` and `draft_accepted_pct`. `ttft_ms` measures first-token latency over the last interval. `mean_first_ms`, `mean_token_ms`, `mean_queue_ms` and `mean_request_ms` are cumulative means.

## GpuTelemetry

| Attributes | Meaning |
| --- | --- |
| `index`, `name`, `vendor`, `pci_slot_name` | Unified index, device identity and PCI address |
| `source`, `pstate` | Primary collector and performance state |
| `util_pct`, `memory_activity_pct` | GPU activity and memory controller activity, in percent |
| `sm_active_pct` | NVIDIA SM activity (%) on supported hardware after successive session polls |
| `vram_used_gib`, `vram_total_gib` | Occupied and total video memory, in GiB |
| `vram_util_pct` | Percentage of total VRAM occupied |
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
| `client_busy_pct` | Busiest engine class across readable Intel DRM clients (%) |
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
| `engine_source` | `clients` for DRM client activity, `device` for device counters or `None` |
| `offline_memory_pages`, `ecc_enabled`, `device_health` | Offline memory page count, current ECC mode and device health |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC, fabric and DCLK frequencies in MHz |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC and memory voltages in mV |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | Voltage regulator temperatures for graphics, SoC and memory in °C |
| `visible_vram_used_gib`, `visible_vram_total_gib` | Used and total CPU-visible VRAM in GiB, a subset of VRAM |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | Cumulative AMD firmware sample count and cycles limited by PROCHOT, package power, socket, regulator or HBM temperature |
| `gtt_used_gib`, `gtt_total_gib` | GPU-mapped system memory, in GiB |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | ECC error counts |
| `pcie_link_gen`, `pcie_link_width` | Negotiated PCIe generation and lane count |
| `pcie_rx_mbps`, `pcie_tx_mbps` | Directional throughput in MiB/s |
| `pcie_permission_denied`, `pcie_link_note` | Traffic access denied flag and diagnostic text for unavailable link data |
| `pcie_capacity_gbps`, `pcie_total_gbps` | Link capacity per direction and measured combined throughput, in decimal GB/s |
| `pcie_estimated`, `pcie_status` | Estimate flag and [counter availability](custom-views/index.md#pcie-readings) |
| `pcie_load_pct`, `pcie_load_estimated` | Load of the busier direction (%) and estimate flag. Combined-only readings provide an estimated lower bound. |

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
| System | `os_pretty`, `kernel_version`, `ram_summary`, `npu_summary`, `per_nic_lines`, `per_disk_lines`, `per_npu_lines` |
| CPU | `cpu_name`, `cpu_physical_cores`, `cpu_logical_cores`, `cpu_cache_l1`, `cpu_cache_l2`, `cpu_cache_l3`, `cpu_instructions` |
| GPU | `gpu_name`, `gpu_driver`, `vram_summary`, `per_gpu_lines` |
| Runtimes | `cuda_version`, `nvml_version`, `rocm_version`, `opencl_version`, `vulkan_version` |

## Vendor functions

`aiz.nvml_gpu_count()` and `aiz.rocm_gpu_count()` return a vendor-specific device count or `None` when the library is unavailable. `aiz.nvml_read_gpu_name(index)` returns a name or `None`. `aiz.nvml_read_telemetry(index)` returns `NvmlTelemetry` or `None`. Use an NVML index for both read functions.

`NvmlTelemetry` exposes `gpu_util_pct`, `mem_util_pct`, `mem_used_gib`, `mem_total_gib`, `power_watts`, `temp_c`, `pstate`, `encoder_util_pct`, `decoder_util_pct`, `gpu_clock_mhz` and `mem_clock_mhz`. Here `mem_util_pct` describes memory activity. Compute occupancy from used and total GiB.

Optional NVML specifications include `compute_capability` as a major/minor pair, `multiprocessor_count`, `mem_transfer_rate_mts`, `mem_bus_width_bits`, `max_mem_bandwidth_gbps` (GB/s) and `max_power_limit_watts`.

Both `NvmlTelemetry` and `GpuTelemetry` expose the optional NVIDIA counters listed above. Unsupported readings return `None`. See [GPU monitoring](cli.md#gpu-monitoring) for interpreting cumulative counters.

The bindings also expose `Sample` with `value`, `unit` and `label`, and `LinuxGpuTelemetry` with Linux sensor fields. The unified GPU functions return `GpuTelemetry`.
