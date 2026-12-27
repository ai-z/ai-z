# AMD GPUs

Use DMON to compare GPU activity, VRAM use, power and clock limits during a workload. AI-Z reads available AMD sensors automatically. See [Enable more readings](#enable-more-readings) if a column stays blank.

## Check a workload

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s pucmfb -c 5 -d 1
```

The first command lists GPU indices. Replace `0` with your AMD GPU index in the second command to take five samples one second apart. A dash (`-`) means a reading is unavailable. Zero is a measured value.

Compare `util` with `mem` and `vram`. A model can occupy 93% of VRAM between requests while memory controller activity falls to 0%. In the Linux dashboard, press **F5** to see which [GPU processes](../processes.md) hold that memory.

## Investigate a clock drop

```sh
ai-z dmon -i 0 -s cpbvh -c 5 -d 1 --csv
```

When `pclk` drops, compare `pwr` with `limit` and check `gtemp`, `hot` and `mtemp`. A `throt` value of 1 means the firmware reports an active limit. The flag alone cannot tell you whether the GPU overheated.

On Linux, group `h` can reveal brief limits between polls. Compare consecutive rows for the same GPU. If `samples` increases by 1,000 and `ppt` by 150, the package power limit applied during **15% of firmware samples**. Skip intervals where a counter resets or `samples` fails to increase. Firmware cycles have no fixed duration in nanoseconds.

## Enable more readings

AMD sensors need no profiling switch in AI-Z. Choose extra columns from the [metric reference](#amd-metric-reference). Availability depends on the GPU, driver, firmware, permissions and AI-Z build.

### Linux driver and firmware

Start with your regular account. Linux can report sensors through the `amdgpu` driver without ROCm.

```sh
ai-z --snapshot
ai-z dmon -i 0 -s uaehtlx -c 3 -d 1 --csv
```

Find the GPU's `pci_slot` and `source` in the snapshot. AI-Z tries `amd-smi` first, then legacy `rocm-smi` for missing basic readings. It fills gaps from `amdgpu-sysfs`, including hardware monitors and the firmware table. A sample can combine all three even though the snapshot names only the primary collector.

If group `h` or PCIe traffic stays blank, replace `0000:01:00.0` below with that PCI address. The AI-Z index can differ from the Linux card number.

```sh
gpu=/sys/bus/pci/devices/0000:01:00.0
readlink "$gpu/driver"
ls -l "$gpu/" | grep -E 'gpu_metrics|pcie_bw|hwmon|ras'
od -An -tu1 -j2 -N2 "$gpu/gpu_metrics"
```

The driver link should end in `amdgpu`. The last command reads the format and revision of [the firmware table](https://docs.kernel.org/gpu/amdgpu/thermal.html#gpu-metrics). For example, `1 3` means v1.3. In the v1 series, combined PCIe traffic first appears in v1.4, JPEG activity in v1.5 and the group `h` counters in v1.6. Individual fields can still be missing.

On a Radeon AI PRO R9700 with v1.3 and no `pcie_bw` file, DMON can show a Gen4 x16 link and `No traffic counters`. Changing permissions cannot supply those missing counters.

### Linux AMD SMI and permissions

For device-wide ECC counts and additional board readings, [install AMD SMI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/install/install.html) for your driver. If the [AMD SMI CLI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/how-to/amdsmi-cli-tool.html) is installed, match its **BDF** to `pci_slot` and use that address below. AI-Z loads the library directly.

```sh
amd-smi list
amd-smi metric -g 0000:01:00.0
```

- **AMD SMI works but AI-Z uses a fallback.** For a [source build](../amd-linux.md#build-options), install the headers including `amd_smi/amdsmi.h`, configure with `-DAI_Z_ENABLE_AMD_SMI=ON` and look for `AMD SMI headers:` in CMake's output. Rebuild and check for `amd-smi` in the output of `./build/ai-z --snapshot`. AI-Z looks for the matching major version of `libamd_smi.so` on the system library path and in `/opt/rocm/lib`.
- **AMD SMI reports an access error.** Compare `id -nG` with the owners and groups in `ls -l /dev/dri /dev/kfd`. If device access is missing, have an administrator grant your account the [GPU access](https://rocm.docs.amd.com/en/latest/install/rocm.html) required on that host, typically through the `render` and `video` groups. Sign out and back in, then repeat both checks as your regular user.
- **DMON shows `Permission denied` in `pcie_mode`.** Check read access to the specific `gpu_metrics` and `pcie_bw` files above. Device group membership does not override sysfs permissions.

### Windows ADLX

Install the [AMD display driver](https://www.amd.com/en/support/download/drivers.html) and use an AI-Z build with ADLX support. Check `hot`, `mtemp`, `rpm` and `volt` on your GPU.

```powershell
ai-z dmon -i 0 -s pfcxl -c 3 -d 1 --csv
```

The driver supplies `amdadlx64.dll`. If [building from source](../installation.md#build-from-source), download the [ADLX SDK](https://gpuopen.com/adlx/) and add `-DAI_Z_ADLX_ROOT=C:/src/ADLX` to the Windows CMake command. Use the directory containing `SDK/Include`. Check for `ADLX headers found`, rebuild and repeat the command with `.\build\Release\ai-z.exe`.

ADLX can also supply GPU activity, clocks, VRAM, PCIe link details and power. AI-Z prefers total board power including memory when available. Windows can supply some basic readings without ADLX. AMD firmware cycle counts and live PCIe traffic are Linux-only in AI-Z.

## AMD metric reference

Combine group letters with [`ai-z dmon -s`](../cli.md#gpu-monitoring). These tables cover the columns AI-Z can read or calculate for AMD GPUs. Each GPU reports a subset. `-s all` also includes other vendors' fields.

In the Linux dashboard, press **3** for DMON, **Tab** to focus on a GPU and **V** to choose columns. A column stays hidden and its switch stays grey until a displayed GPU reports a value.

### GPU and media engines

AI-Z keeps combined video activity in `vid`. The AMD collectors leave `enc` and `dec` blank. When only per-engine readings are available, AI-Z uses the busiest engine of each type.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `u` | `util` | % | GPU busy time. |
| `u` | `vid` | % | Combined multimedia or Video Core Next (VCN) activity. |
| `a` | `jpeg` | % | JPEG engine activity. |

### VRAM and system memory

CPU-visible VRAM is part of total VRAM. The Graphics Translation Table (GTT) lets the GPU use system memory.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `u` | `mem` | % | Memory controller activity. |
| `m` | `used` | MiB | VRAM in use. |
| `m` | `total` | MiB | Total VRAM reported by the driver. |
| `m` | `vram` | % | Share of total VRAM in use. |
| `i` | `free` | MiB | Total minus used VRAM. AI-Z calculates this even on AMD GPUs. |
| `x` | `visused` | MiB | CPU-visible VRAM in use. |
| `x` | `vistotal` | MiB | Total CPU-visible VRAM. |
| `x` | `gtt` | MiB | System memory in use through the GTT. |
| `x` | `gtttotal` | MiB | Total GTT capacity. |

### Clocks and cooling

For clocks with multiple instances, AI-Z uses the first available reading.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | Graphics clock. |
| `c` | `mclk` | MHz | Memory clock. |
| `a` | `vclk` | MHz | Video engine clock (VCLK). |
| `x` | `dclk` | MHz | Video engine DCLK. |
| `x` | `socclk` | MHz | System-on-chip (SoC) clock. |
| `x` | `fclk` | MHz | Fabric clock. |
| `b` | `pstate` | — | Performance state or policy, such as `auto`. |
| `p` | `gtemp` | °C | GPU temperature, typically the edge sensor. |
| `p` | `hot` | °C | Hotspot or junction temperature. |
| `p` | `mtemp` | °C | VRAM temperature. |
| `x` | `vrgfx` | °C | Graphics voltage regulator temperature. |
| `x` | `vrsoc` | °C | SoC voltage regulator temperature. |
| `x` | `vrmem` | °C | Memory voltage regulator temperature. |
| `f` | `fan` | % | Fan control duty cycle (PWM). |
| `f` | `rpm` | RPM | Measured fan speed. |

### Power and voltage

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `p` | `pwr` | W | Main power reading. Linux prefers average power when available. |
| `b` | `limit` | W | Configured power limit. |
| `b` | `avgpwr` | W | Average power over the device's measurement window. |
| `b` | `instpwr` | W | Instantaneous power. |
| `b` | `energy` | mJ | Cumulative energy. Divide the change between samples by 1,000 for joules. Skip resets. |
| `x` | `volt` | mV | Graphics core voltage. |
| `x` | `socvolt` | mV | SoC voltage. |
| `x` | `memvolt` | mV | Memory voltage. |

### Firmware limits

Group `h` counts firmware sampling cycles. Use [changes between polls](#investigate-a-clock-drop) to measure how often a limit applied.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `v` | `throt` | 0/1 | Whether any firmware throttle flag is set. |
| `h` | `samples` | cycles | Total firmware samples. |
| `h` | `prochot` | cycles | Samples with the PROCHOT thermal signal active. |
| `h` | `ppt` | cycles | Samples limited by Package Power Tracking (PPT). |
| `h` | `socketthm` | cycles | Samples limited by socket temperature. |
| `h` | `vrthm` | cycles | Samples limited by voltage regulator temperature. |
| `h` | `hbmthm` | cycles | Samples limited by high-bandwidth memory (HBM) temperature. |

### PCIe traffic and link

Use `pcie_mode` to interpret the [traffic readings](../custom-views/index.md#pcie-readings).

- **`Sampling`** means the first [packet count](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw) is pending. Allow at least a second. **`Counter read failed`** means the driver returned no usable count.
- **`Estimated RX/TX`** assumes maximum payloads and can overstate small transfers.
- **`Combined only`** means the firmware supplies just the total. AI-Z leaves both directions blank and uses half the total as a lower bound for the busier direction. A `~` marks estimated link load even when `est` is 0.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `t` | `rxpci` | MiB/s | Data received by the GPU. |
| `t` | `txpci` | MiB/s | Data sent by the GPU. |
| `t` | `pcie` | GB/s | Combined traffic in both directions. |
| `t` | `est` | 0/1 | 1 for estimated traffic, 0 for a firmware total. |
| `l` | `gen` | — | Negotiated PCIe generation. |
| `l` | `lanes` | — | Negotiated lane count. |
| `l` | `replays` | count | Cumulative PCIe retransmissions. |
| `x` | `cap` | GB/s | Theoretical one-way capacity at the current generation and width. |
| `x` | `link` | % | Busier direction as a share of one-way capacity. |
| `x` | `pcie_mode` | — | Traffic source or reason rates are unavailable. |

### ECC errors

AMD SMI can report device-wide error counts. For missing counts, AI-Z checks `ras/umc_err_count` on Linux. That file covers only the memory controller.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `e` | `ecc_cor` | count | Correctable errors. |
| `e` | `ecc_unc` | count | Uncorrectable errors. |
| `e` | `ecc_def` | count | Deferred errors. |

## Snapshot details

On Linux, [`ai-z --snapshot`](../cli.md#json-snapshots) omits missing readings. See [AMD on Linux](../amd-linux.md#json-export) for the full field list, [Python attributes](../amd-linux.md#python-readings) and [ROCm benchmarks](../amd-linux.md#rocm-benchmarks).

| DMON | Snapshot field | Python attribute |
| --- | --- | --- |
| `mem` | `memory_activity` | `memory_activity_pct` |
| `vram` | `vram_util` and legacy `mem_util` | Calculate from `vram_used_gib` and `vram_total_gib` |
| `gtt` | `gtt_used` in GiB | `gtt_used_gib` |
| `samples`, `ppt` | `sample_cycles`, `ppt_cycles` | `sample_cycles`, `ppt_cycles` |
| `pcie_mode` | `pcie_status` | `pcie_status` |
