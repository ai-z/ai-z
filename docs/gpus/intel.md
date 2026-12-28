# Intel GPUs

Use DMON to check engine activity, memory bandwidth, power and errors. AI-Z reads Intel drivers directly without requiring `xpu-smi`.

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s uciq -c 3 -d 0.5 --csv
```

The first command lists GPU indices. Replace `0` with the Intel GPU index. The second command samples activity, clocks, Intel counters and hardware errors three times. Rates need two polls. A dash means the reading is missing. Zero is a measured value.

On Linux, the Overview and Timelines charts show **Clients** when Intel device-wide utilization is unavailable. This percentage covers the busiest engine class across GPU clients AI-Z can read. Activity in other sessions or short-lived clients can be missed. Use `ai-z dmon -s uiv -c 3` to see client activity, engine activity and throttle status together.

## Enable EU profiling

EU profiling shows how much time execution units (EUs) spend running, stalled or idle. On Linux, open **F4 → Sampling → Intel EU profiling**. Press **Space** to turn it on, press **S** to save, then restart AI-Z. This sets `intelEuProfiling=true` in [config.ini](../cli.md#configuration-files). Profiling defaults to off. An explicit `ZET_ENABLE_METRICS=1` or `ZET_ENABLE_METRICS=0` overrides the saved setting for that process.

On Windows, set `$env:ZET_ENABLE_METRICS = "1"` in PowerShell and run `ai-z dmon -s i -c 3 -d 0.5 --csv` in the same session.

For a single run on Linux, set the variable on the command line.

```sh
ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
```

In the second and third samples for your GPU, look for `euact`, `eustall` and `euidle`. The first poll opens the Level Zero stream. On newer GPUs, AI-Z reads `XVE_ACTIVE` and `XVE_STALL`. If the driver omits idle time, AI-Z subtracts active and stalled percentages from 100.

### Linux Xe permissions

The profiling switch asks the driver for counters. Linux controls who may open the stream. Check the [Xe driver setting](https://dgpu-docs.intel.com/configuration-and-optimization/profiling/pytorch-profiler/scope-profiler.html#requirements) first.

```sh
sysctl dev.xe.observation_paranoid
```

If the value is already `0`, leave it unchanged and try the unprivileged command above.

**Keep the restriction in place.** With [`dev.xe.observation_paranoid=1`](https://codebrowser.dev/linux/linux/drivers/gpu/drm/xe/xe_oa.c.html#2063), an ordinary user can get a permission error even when the GPU supports EU stall. An administrator can run a trusted, system-installed AI-Z binary for one short capture while keeping the setting at `1`. The command enables profiling for that run.

```sh
sudo env ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
```

**Allow regular users temporarily.** On a dedicated machine, an administrator can change the setting from `1` to `0`. This exposes GPU activity across users to processes with device access. Get administrator approval on shared hosts. Run the sample as your own user and restore `1` immediately afterward, even if sampling fails.

```sh
sudo sysctl -w dev.xe.observation_paranoid=0
ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
sudo sysctl -w dev.xe.observation_paranoid=1
```

On Linux, check for the [Intel metric libraries](https://dgpu-docs.intel.com/configuration-and-optimization/profiling/pytorch-profiler/scope-profiler.html#requirements) if metric groups are missing. Some distributions package them as `intel-metrics-discovery` and `intel-metrics-library`.

If the Xe setting is missing, check the driver. The older `i915` driver uses [a separate permission setting](https://github.com/intel/opencl-intercept-layer/blob/main/docs/mdapi.md). Windows uses its own driver permissions. If all three fields stay blank, check that the Intel Level Zero runtime provides a time-based EU or XVE metric group, close other GPU profilers and restart AI-Z.

## Windows readings

On Intel Arc and Iris GPUs, AI-Z can use Intel Graphics Control Library (IGCL) to fill gaps in Level Zero readings. Depending on the driver, you can see GPU usage, GPU and memory clocks and temperatures, fan speed, power draw and throttling reasons. Windows D3DKMT can supply missing power, temperature and memory clock readings.

If you see `PCIE:--`, update the Intel graphics driver and run `ai-z dmon -s l -c 3` to check `gen` and `lanes`. On some systems, IGCL's `ctlPciGetState()` returns [error `0x40000019`](https://github.com/intel/drivers.gpu.control-library/issues/115). AI-Z then tries Windows SetupAPI, but the link speed and width can remain unavailable.

## Intel metric reference

The tables list the DMON columns AI-Z can populate for Intel GPUs. Use the group letters with [`ai-z dmon -s`](../cli.md#gpu-monitoring). `-s all` also includes fields for other vendors. Each GPU exposes a subset depending on its hardware, driver and permissions. Only the three EU percentages require the profiling switch.

Press **3** for DMON and **V** for column settings. A column stays hidden and its switch stays grey until a displayed GPU reports a value. With multiple GPUs, press **Tab** to check one card. A later gap leaves the switch available.

### Engines and execution units

Engine activity can overlap. Do not add the percentages. AI-Z uses the highest reported activity for each engine class.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `u` | `util` | % | Overall busy time. AI-Z can use the busiest engine when a device total is missing. |
| `u` | `clients` | % | Busiest engine class across readable Intel DRM clients |
| `i` | `compute` | % | Compute engine activity. |
| `i` | `render` | % | Render engine activity. |
| `i` | `copy` | % | Copy engine activity during data transfers. |
| `i` | `3d` | % | Activity reported by 3D engines. |
| `u` | `enc` | % | Video encoder activity. |
| `u` | `dec` | % | Video decoder activity. |
| `u` | `vid` | % | Combined media or codec activity when reported by the driver. |
| `i` | `enhance` | % | Media enhancement engine activity, such as video post-processing. |
| `i` | `engsrc` | — | `device` covers device counters. `clients` covers only readable Linux DRM clients. |
| `i` | `euact` | % | Time EUs spent executing instructions. |
| `i` | `eustall` | % | Time EUs had work but could not issue instructions, for example while waiting for data. |
| `i` | `euidle` | % | Time EUs had no work to execute. |

### Memory and bandwidth

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `m` | `used` | MiB | Device memory in use. |
| `m` | `total` | MiB | Total device memory reported by the driver. |
| `i` | `free` | MiB | Remaining device memory, calculated as total minus used. |
| `m` | `vram` | % | Share of total device memory in use. |
| `i` | `memrd` | MB/s | Data read from GPU memory per second. |
| `i` | `memwr` | MB/s | Data written to GPU memory per second. |
| `i` | `membw` | % | Read plus write throughput divided by reported peak bandwidth. Requires a known peak. |

### Clocks and cooling

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | Current GPU core clock. |
| `c` | `mclk` | MHz | Current memory clock. |
| `a` | `vclk` | MHz | Current media engine clock. |
| `p` | `gtemp` | °C | GPU temperature, with the global sensor as a fallback. |
| `p` | `mtemp` | °C | GPU memory temperature. |
| `i` | `board` | °C | Board temperature. |
| `i` | `vrtemp` | °C | Voltage regulator temperature. |
| `f` | `rpm` | RPM | Fastest reported fan speed in revolutions per minute. |
| `f` | `fan` | % | Highest fan speed percentage reported by the driver. |
| `v` | `throt` | 0/1 | Whether a GPU frequency limit is active. |
| `i` | `reason` | — | Active limits, such as power or temperature. Several may apply at once. |

### Power and energy

Card readings can include the GPU package. Adding them together can double-count consumption.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `p` | `pwr` | W | Main power reading. Uses average card power when available. |
| `b` | `avgpwr` | W | Average card power over the measurement interval. |
| `b` | `instpwr` | W | Instantaneous card power. |
| `b` | `energy` | mJ | Cumulative card energy. Subtract consecutive samples to measure consumption. |
| `i` | `pkgpwr` | W | Average GPU package power. |
| `i` | `pkgmj` | mJ | Cumulative GPU package energy. |
| `b` | `limit` | W | Configured card power limit. Can fall back to the burst limit. |
| `i` | `burst` | W | Short-duration power limit. |
| `i` | `peak` | W | Peak power limit. |
| `i` | `maxlim` | W | Highest configurable card power limit. |
| `x` | `volt` | mV | GPU core voltage. |
| `x` | `memvolt` | mV | Memory voltage. |

### PCIe and Xe Link

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `l` | `gen` | — | Negotiated PCIe generation. |
| `l` | `lanes` | — | Negotiated PCIe lane count. |
| `l` | `replays` | count | Cumulative PCIe retransmissions. |
| `t` | `rxpci` | MiB/s | PCIe traffic received by the GPU. |
| `t` | `txpci` | MiB/s | PCIe traffic sent by the GPU. |
| `t` | `pcie` | GB/s | Total PCIe traffic in both directions. |
| `t` | `est` | 0/1 | Whether PCIe traffic is estimated. Direct Intel counters show zero. |
| `x` | `cap` | GB/s | Theoretical one-way bandwidth of the negotiated link. |
| `x` | `link` | % | Busier PCIe direction as a share of one-way capacity. |
| `x` | `pcie_mode` | — | PCIe counter status, including permission errors. |
| `i` | `xerx` | MB/s | Total received across reporting Xe Link ports. |
| `i` | `xetx` | MB/s | Total sent across reporting Xe Link ports. |

### Errors and health

In each [Level Zero error category](https://github.com/oneapi-src/level-zero/blob/master/include/zes_api.h#L7979-L8001), `_cor` counts correctable errors and `_unc` counts uncorrectable errors. These are cumulative counters. Compare successive samples on the same GPU and skip intervals where a counter resets.

| Group | DMON | Unit | Meaning |
| --- | --- | --- | --- |
| `q` | `health` | — | Driver assessment of the device, from healthy to failed. |
| `q` | `ecc_on` | 0/1 | Whether memory error correction (ECC) is enabled. |
| `q` | `offline` | pages | Memory pages taken out of service. |
| `e` | `ecc_cor`, `ecc_unc` | count | Memory errors. |
| `q` | `reset_cor`, `reset_unc` | count | Engine resets attempted by the driver. |
| `q` | `prog_cor`, `prog_unc` | count | Programming errors reported by the GPU. |
| `q` | `drv_cor`, `drv_unc` | count | Low-level driver communication errors. |
| `q` | `comp_cor`, `comp_unc` | count | Errors in compute hardware. |
| `q` | `noncomp_cor`, `noncomp_unc` | count | Errors in fixed-function hardware. |
| `q` | `noncomp_tot` | count | Sum of both non-compute counts when both are known. |
| `q` | `cache_cor`, `cache_unc` | count | Cache errors. |
| `q` | `cache_tot` | count | Sum of both cache error counts when both are known. |
| `q` | `disp_cor`, `disp_unc` | count | Display subsystem errors. |
| `q` | `scale_cor`, `scale_unc` | count | Scale Fabric interconnect errors. |
| `q` | `l3fab_cor`, `l3fab_unc` | count | Errors in the L3 cache interconnect. |
| `q` | `pcie_cor`, `pcie_unc` | count | PCIe errors. |
| `q` | `fabric_cor`, `fabric_unc` | count | Interconnect errors within the system-on-chip. |
| `q` | `soc_cor`, `soc_unc` | count | Internal system-on-chip errors. |

## Snapshot details

Use `ai-z --snapshot` for individual engines, ports and error categories. Missing fields are omitted. The [Python API](../python-api.md) provides the same breakdown in `engine_util_pct`, `xe_link_mbps` and `ras_errors`.

| Snapshot field | Meaning |
| --- | --- |
| `client_busy` | Busiest engine class across readable Intel DRM clients (%) |
| `engine_*` | Individual engine or engine group activity in percent. Tile and engine indices identify the counter. |
| `xe_link_port_*_rx`, `xe_link_port_*_tx` | Receive and transmit rates per Xe Link port in MB/s. |
| `ras_*` | Reliability, availability and serviceability error counts by category and severity. |
| `source` | Collector used. A `+fdinfo` suffix means Linux client counters supplied the engine breakdown. |

AI-Z loads Level Zero Sysman at runtime. Linux can fill gaps from sysfs and hwmon. See [Hardware](../hardware.md#gpu-specifications) for specifications and [Custom views](../custom-views/index.md#gpu-board-sensors) for dashboard metric IDs.
