# AMD GPUs on Linux

Run `ai-z --snapshot` to see which sensors your installed driver exposes. For interactive monitoring, see the [DMON guide](custom-views/index.md#gpu-board-sensors).

## How AI-Z gets a reading

AI-Z enumerates Linux DRM cards and matches AMD devices by PCI address. On mixed systems, NVML devices come first, followed by the remaining DRM devices in card order. Use the PCI address to identify a board across runs.

The collector tries [AMD SMI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/reference/amdsmi-cpp-api/functions.html) first. Legacy ROCm SMI can supply missing utilization, VRAM, power and temperature. Linux `amdgpu` sysfs, hwmon and recognized firmware tables fill remaining fields. The source string identifies the primary collector. A sample can combine several sources. A reported zero is valid.

Run `ai-z dmon -s ubalhx -c 2 --csv` to compare two samples. The power averaging window depends on the device. For multi-instance clocks AI-Z uses the first reported clock. For JPEG and VCN it uses the busiest reported engine when the driver supplies only per-engine activity. Combined video activity stays separate from encoder and decoder readings.

On GPUs that expose firmware cycles, divide the change in `ppt` by the change in `samples` and multiply by 100 to get the percentage of samples limited by package power. Compare the same GPU, skip resets and require a positive change in `samples`. A cycle has no fixed duration in nanoseconds. Each GPU reports only the fields its driver and firmware support.

### Build options

Both options default to enabled for a fresh Linux build. Run these commands from the repository root to enable them in an existing build.

```sh
cmake -S . -B build -DAI_Z_ENABLE_AMD_SMI=ON -DAI_Z_ENABLE_HIP=ON
cmake --build build --parallel 4 --config Release
```

- `AI_Z_ENABLE_AMD_SMI` checks for a compatible `amd_smi/amdsmi.h`. At runtime, AI-Z loads the matching major version of `libamd_smi.so`.
- `AI_Z_ENABLE_HIP` includes the **ROCm** benchmark column even when the build machine has no ROCm development headers. Host transfers use `libamdhip64.so`. Arithmetic, VRAM, decode, layer placement, quantized GEMV and attention also need the matching `libhiprtc.so` at runtime. GEMM and prefill use `librocblas.so` from the HIP runtime directory and work without HIPRTC.

The binaries start without ROCm. The HIP loader checks an absolute `ROCM_PATH` prefix, the system library search path and `/opt/rocm/lib`. AMD SMI headers are optional for benchmarks, Linux monitoring and process accounting.

## Processes

Press **F5** or **P**. The table lists accessible processes belonging to the current user. Widen the terminal to see GTT, the system memory mapped for GPU use. A PID using two adapters can have a row for each. AI-Z reads [DRM client statistics](https://docs.kernel.org/gpu/drm-usage-stats.html) from `/proc/<pid>/fdinfo`, counts duplicated descriptors once per client and prefers resident VRAM and GTT over allocated bytes. Shared allocations can be counted for multiple clients, so process totals may differ from device totals.

GPU activity needs two valid samples. AI-Z measures changes in graphics and compute engine time, accounts for reported engine capacity and shows the busier engine because the two can overlap. Missing counters and resets leave the reading unavailable.

## JSON export

`--snapshot` outputs formatted strings and omits unavailable readings. The GPU entry includes `device_name`, `pci_slot` and `source` when available.

| Fields | Meaning |
| --- | --- |
| `gpu_util`, `memory_activity` | GPU and memory controller activity in percent |
| `vram_used`, `vram_total`, `vram_util` | VRAM in GiB and the percentage occupied. `mem_util` preserves the existing occupancy field |
| `gpu_clock`, `mem_clock`, `pstate` | Graphics and memory clocks in MHz and the reported performance state or policy |
| `temp`, `hotspot_temp`, `memory_temp` | GPU, junction and VRAM temperatures in °C |
| `power_draw`, `power_limit`, `voltage` | Power and current cap in watts, graphics voltage in mV |
| `fan_rpm`, `fan_speed` | Tachometer RPM and PWM duty percentage |
| `throttled` | Whether the firmware throttle mask is nonzero. The flag alone cannot diagnose overheating |
| `video_activity`, `encoder_util`, `decoder_util` | Combined video activity and any independently reported engine percentages |
| `soc_clock`, `fabric_clock`, `dclk` | SoC, fabric and DCLK frequencies in MHz |
| `soc_voltage`, `mem_voltage` | SoC and memory voltages in mV |
| `vr_gfx_temp`, `vr_soc_temp`, `vr_mem_temp` | Voltage regulator temperatures for graphics, SoC and memory in °C |
| `visible_vram_used`, `visible_vram_total` | Used and total CPU-visible VRAM in GiB, a subset of VRAM |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | Cumulative AMD firmware sample count and cycles limited by PROCHOT, package power, socket, regulator or HBM temperature |
| `power_average`, `power_instant`, `energy` | Average and instantaneous power in W, cumulative energy in mJ |
| `jpeg_util`, `video_clock` | JPEG engine activity in percent and video VCLK in MHz |
| `pcie_replay_count` | Cumulative PCIe replay count |
| `gtt_used`, `gtt_total` | Graphics Translation Table memory in GiB |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | Counts from AMD SMI or, when available, the memory controller's RAS counters |
| `pcie_gen`, `pcie_width`, `pcie_capacity` | Current link and theoretical GB/s per direction |
| `pcie_rx`, `pcie_tx`, `pcie_total`, `pcie_status` | Available traffic readings and their limitations, described in the [PCIe guide](custom-views/index.md#pcie-readings) |

## Python readings

`aiz.sample_gpu(index)` and `aiz.sample_all_gpus()` return numeric readings with `None` for unavailable sensors. Zero and `False` are valid readings. Match devices by `pci_slot_name` when comparing with `aiz.enumerate_gpus()`, which uses DRM card order. The unified sampler lists NVML devices first.

| Other sensor attributes | Units or interpretation |
| --- | --- |
| `gpu_clock_mhz`, `mem_clock_mhz` | Clocks in MHz |
| `memory_activity_pct` | Memory controller activity in percent, independent of allocated VRAM |
| `hotspot_c`, `memory_temp_c` | Junction and VRAM temperatures in °C |
| `power_limit_watts`, `voltage_mv` | Current power cap and graphics voltage |
| `fan_rpm`, `fan_pct` | Fan speed and PWM duty |
| `throttled` | Boolean indicating a nonzero throttle mask |
| `video_activity_pct`, `encoder_util_pct`, `decoder_util_pct` | Combined multimedia activity and independent engine percentages when reported |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC, fabric and DCLK frequencies in MHz |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC and memory voltages in mV |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | Voltage regulator temperatures for graphics, SoC and memory in °C |
| `visible_vram_used_gib`, `visible_vram_total_gib` | Used and total CPU-visible VRAM in GiB, a subset of VRAM |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | Cumulative AMD firmware sample count and cycles limited by PROCHOT, package power, socket, regulator or HBM temperature |
| `power_average_watts`, `power_instant_watts`, `energy_mj` | Average and instantaneous power in W, cumulative energy in mJ |
| `jpeg_util_pct`, `video_clock_mhz` | JPEG engine activity in percent and video VCLK in MHz |
| `pcie_replay_count` | Cumulative PCIe replay count |
| `gtt_used_gib`, `gtt_total_gib` | GPU-mapped system memory in GiB |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | Device or memory controller error counts |
| `pcie_link_gen`, `pcie_link_width`, `pcie_capacity_gbps` | Negotiated link and theoretical decimal GB/s each way |
| `pcie_rx_mbps`, `pcie_tx_mbps` | Directional rates in MiB/s (1,048,576 bytes per second) |
| `pcie_total_gbps`, `pcie_estimated`, `pcie_status` | Combined decimal GB/s, estimate flag and counter availability |

A one-shot sample can take about a second per GPU on Linux drivers that measure packet counts during a `pcie_bw` read.

## ROCm benchmarks

Press **F3** and select the **ROCm** column, or run `ai-z --bench-report`. The column uses AMD’s HIP runtime. The detail line and exported report identify the tests as **ROCm HIP**.

If only Vulkan appears, press **D** and select an unavailable cell to see the reason. Check that the current user can access the card through `rocminfo` and that `HIP_VISIBLE_DEVICES` and `ROCR_VISIBLE_DEVICES` include it. AI-Z requires a unique PCI address match. Older packages could omit the entire HIP column if the build machine lacked ROCm headers. After a source build, launch `./build/ai-z` to use the new executable.

OpenCL is a separate column. Linux builds can use OpenCL headers from ROCm. If the system OpenCL loader finds no platforms, AI-Z also checks for AMD’s standalone `libamdocl64.so` under the ROCm library directory, including its `opencl` subdirectory. Explicit ICD selections take precedence.

The host-transfer test copies pinned memory in each direction and verifies the returned bytes. RX is host to GPU and TX is GPU to host. This works even on a Radeon AI PRO R9700 that exposes no live PCIe traffic counters. Running it creates traffic and can compete with other workloads.

VRAM Read, Write and Copy target 256 MiB buffers on the GPU. If the full set of buffers cannot be allocated, HIP retries with 128 MiB. Read and Write count one pass over the data. Copy counts the bytes read from one buffer and written to the other. AI-Z uses HIP events for timing and checks sample values after the runs.

The FP16, FP32 and FP64 tests measure fused multiply-add throughput. INT4 and INT8 use packed signed dot products. An asterisk marks the fallback that unpacks the lanes when the compiler cannot target a packed instruction. They count multiply and add separately. These microbenchmarks exclude compilation and warmup and check the computed results. They measure the generated kernels, so throughput can differ from peak matrix hardware ratings or model inference speeds.

To run the HIP checks on visible AMD GPUs in a test build, run `AI_Z_TEST_HIP=1 ctest --test-dir build -C Release --output-on-failure`. Normal tests run with simulated sensor data and require no GPU.
