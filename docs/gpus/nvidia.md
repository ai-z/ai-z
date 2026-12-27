# NVIDIA GPUs

Use DMON to compare GPU activity, VRAM use, power and clock limits during a workload. AI-Z loads the NVIDIA Management Library (NVML) from the installed driver.

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s pucmt -c 5 -d 1
```

The first command lists GPU indices. Replace `0` with your NVIDIA GPU index in the second command to take five samples one second apart. A dash (`-`) means a reading is unavailable. Zero is a measured value. See the [metric reference](#nvidia-metric-reference) for all groups and units.

## Compare utilization and memory

- **Is the GPU busy?** `util` measures the fraction of time a kernel ran. `sm` measures the share of streaming multiprocessors (SMs) that were busy. A small kernel can keep `util` high while leaving many SMs idle.
- **Is the model moving data?** A model can keep `vram` high between requests while `mem` falls close to zero. Watch `rxpci` and `txpci` for transfers over PCIe. In the Linux dashboard, press **F5** to identify [GPU processes](../processes.md).

## Check power and clock limits

```sh
ai-z dmon -i 0 -s pcbrvfla -c 5 -d 1 --csv
```

When `pclk` drops, compare `pwr` with `limit` and check `gtemp` and `throt`. A brief slowdown can end between polls. Group `r` records cumulative time in nanoseconds. If `pwrcap` increases by 250,000,000 over one second, the power limit applied for 250 ms. Thermal counters can overlap, so avoid adding them together.

Compare `avgpwr` and `instpwr` to spot short spikes. For energy in joules, subtract consecutive `energy` readings on the same GPU and divide by 1000. Skip intervals where a counter resets.

## Enable SM activity

AI-Z automatically requests `sm` with group `u`. Run this from your regular account and check the **second and third samples**.

```sh
ai-z dmon -i 0 -s u -c 3 -d 0.5 --csv
```

The first poll establishes a baseline. [NVML GPU Performance Monitoring (GPM)](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmFunctions.html) needs two successful samples more than 100 ms apart. If `sm` shows a number, including zero, access already works. This is the only GPM metric AI-Z requests.

### Check the GPM stream

If `sm` stays blank, check the GPU and driver first. NVIDIA documents GPM for supported Hopper and newer GPUs. Many GeForce cards provide `util` without a separate SM reading.

Use NVIDIA's index for [`nvidia-smi`](https://docs.nvidia.com/deploy/nvidia-smi/) commands. If indices differ, match the PCI address in the first command's output with [Hardware](../hardware.md#gpu-specifications) (**F2** in the Linux dashboard).

```sh
nvidia-smi --query-gpu=index,pci.bus_id,name,driver_version --format=csv
nvidia-smi gpm -i 0 -g
```

Stream controls are available on supported Linux and Windows TCC systems. If the driver reports **No GPM capable devices found**, leave permissions alone. An unrecognized command means that version of the tool lacks the check.

If the stream is **disabled**, an administrator can enable it for that GPU with `nvidia-smi gpm -i 0 -s 1`. Check the state again with `-g`, then rerun the three samples from your regular account. To restore a previously disabled stream, run `nvidia-smi gpm -i 0 -s 0` as administrator.

On Linux, compare AI-Z's `sm` with **smutil** (GPM metric 2) in the following output. NVIDIA's ordinary **sm** column tracks GPU busy time. This command also requests [SM occupancy (3), Tensor Core activity (5) and DRAM bandwidth utilization (10)](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html). AI-Z does not display those three counters.

```sh
nvidia-smi dmon -i 0 --gpm-metrics 2,3,5,10 -c 3
```

### Linux counter permissions

[NVIDIA's profiling permissions](https://developer.nvidia.com/ERR_NVGPUCTRPERM) control access to restricted performance counters separately from the GPM stream. A dash alone does not establish a permission problem. On a supported GPU, an administrator can check the loaded driver setting and compare one run of a trusted, system-installed AI-Z with the unprivileged sample.

```sh
grep RmProfilingAdminOnly /proc/driver/nvidia/params
sudo ai-z dmon -i 0 -s u -c 3 -d 0.5 --csv
```

If the same fields are missing as administrator, leave the policy unchanged. A value of `0` allows profiling for all users. A value of `1` restricts profiling to privileged users by default. Keep that restriction for one-off captures. Broader access can reveal other users' GPU activity.

- **Shared hosts.** On R610 and later, an administrator can grant a specific account read access to the `profiler-device` capability. Follow [NVIDIA's per-user instructions](https://developer.nvidia.com/ERR_NVGPUCTRPERM) to identify the device node and grant access.
- **Dedicated machines.** If the elevated test confirms a permission issue and all local users are trusted, an administrator can set the following option in `/etc/modprobe.d/nvidia-profiling.conf`. Update any existing setting instead of defining it twice.

```ini
options nvidia NVreg_RestrictProfilingToAdminUsers=0
```

If the driver loads from the initial RAM disk, rebuild it with `sudo update-initramfs -u -k all` on Debian or Ubuntu, or `sudo dracut --regenerate-all -f` on Red Hat systems. Reboot, check the loaded value again and repeat the unprivileged test. To restore the restriction, set the option to `1`, repeat the rebuild if needed and reboot.

### Windows counter permissions

If an NVIDIA tool reports `ERR_NVGPUCTRPERM`, repeat the three-sample test in a terminal opened with **Run as administrator**. If elevation makes no difference, keep the current permissions. On a dedicated machine where all users are trusted, an administrator can change the [driver setting](https://developer.nvidia.com/ERR_NVGPUCTRPERM).

- **NVIDIA App 11.0.6 or later.** Open **System → Advanced → Developer → Manage GPU Performance Counters** and allow all users.
- **NVIDIA Control Panel**, where available. Under **Desktop**, check **Enable Developer Settings**. Open **Developer → Manage GPU Performance Counters**, allow all users and select **Apply**.

Retest from a normal terminal. Select the administrator-only option again to restore the restriction. These controls cannot add GPM support to a GPU.

## NVIDIA metric reference

Combine the group letters with [`ai-z dmon -s`](../cli.md#gpu-monitoring). The tables cover the columns AI-Z can populate through NVML or calculate from its readings. `-s all` also includes other vendors' fields. AI-Z's NVIDIA collector leaves `mtemp`, `hot`, `vid` and the ECC counters empty.

In the Linux dashboard, press **3** for DMON, **Tab** to focus on a GPU and **V** to choose columns. A column stays hidden and its switch stays grey until a displayed GPU reports a value.

### GPU and media engines

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `u` | `util` | % | Time with at least one GPU kernel running. |
| `u` | `sm` | % | Average share of busy streaming multiprocessors. Requires GPM. |
| `u` | `enc` | % | Video encoder activity. |
| `u` | `dec` | % | Video decoder activity. |
| `a` | `jpeg` | % | JPEG engine activity. |
| `a` | `ofa` | % | Optical flow accelerator activity. |

### Memory and BAR1

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `u` | `mem` | % | Time spent reading or writing GPU memory. |
| `m` | `used` | MiB | VRAM in use. |
| `m` | `total` | MiB | Total VRAM reported by the driver. |
| `m` | `vram` | % | Share of total VRAM in use. |
| `i` | `free` | MiB | Total minus used VRAM. AI-Z calculates this even on NVIDIA GPUs. |
| `l` | `bar1` | MiB | Space in use in the BAR1 window that maps VRAM for the CPU or peer devices. |
| `l` | `bar1total` | MiB | Total size of the BAR1 window. |

### Clocks and cooling

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | Current graphics clock. |
| `c` | `mclk` | MHz | Current memory clock. |
| `a` | `vclk` | MHz | Current video engine clock. |
| `b` | `pstate` | — | Current performance state. P0 is the highest performance state. |
| `p` | `gtemp` | °C | GPU temperature. |
| `f` | `fan` | % | Fan speed requested by the driver. |
| `f` | `rpm` | RPM | Measured speed of the first fan. |

### Power and energy

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `p` | `pwr` | W | Main power reading. Averaging depends on the GPU. |
| `b` | `limit` | W | Current GPU power limit. |
| `b` | `avgpwr` | W | Average power over the driver's measurement window. |
| `b` | `instpwr` | W | Instantaneous power. |
| `b` | `energy` | mJ | Cumulative energy consumed by the device. |

### Clock limits

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `v` | `throt` | 0/1 | Active power cap, thermal limit, hardware slowdown or power brake. Idle alone gives zero. |
| `r` | `pwrcap` | ns | Cumulative time under the power cap. |
| `r` | `thermal` | ns | Time limited by the thermal policy. |
| `r` | `swtherm` | ns | Time software reduced clocks due to temperature. |
| `r` | `hwtherm` | ns | Time hardware reduced clocks due to temperature. |
| `r` | `hwbrake` | ns | Time an external power brake signal was active, for example from the power supply. |

### PCIe traffic and link

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `t` | `rxpci` | MiB/s | Data received by the GPU. |
| `t` | `txpci` | MiB/s | Data sent by the GPU. |
| `t` | `pcie` | GB/s | Combined traffic in both directions. |
| `t` | `est` | 0/1 | Estimate flag. Direct NVML rates show zero. |
| `l` | `gen` | — | Negotiated PCIe generation. |
| `l` | `lanes` | — | Negotiated lane count. |
| `l` | `replays` | count | Cumulative PCIe retransmissions since reset. |
| `x` | `cap` | GB/s | Theoretical one-way capacity at the current generation and width. |
| `x` | `link` | % | Busier direction as a share of one-way capacity. |
| `x` | `pcie_mode` | — | Counter status. `RX/TX` means both directions are available. |

## Snapshot details

On Linux, use [`ai-z --snapshot`](../cli.md#json-snapshots) for a single reading. Look for `nvml` in `source`. Missing fields are omitted. Use DMON for `sm`, which needs consecutive polls. The [Python API](../python-api.md#gputelemetry) exposes numeric readings.

| DMON | Snapshot field | Python attribute |
| --- | --- | --- |
| `mem` | `memory_activity` | `memory_activity_pct` |
| `vram` | `vram_util` and legacy `mem_util` | Calculate from `vram_used_gib` and `vram_total_gib` |
| `bar1`, `bar1total` | `bar1_used`, `bar1_total` in bytes | `bar1_used_bytes`, `bar1_total_bytes` |
| `energy` | `energy` in mJ | `energy_mj` |
| `pwrcap` | `power_cap_time` in ns | `power_cap_ns` |
