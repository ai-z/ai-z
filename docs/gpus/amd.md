# AMD GPUs

Check GPU load, memory pressure and temperature together. AI-Z uses AMD SMI, ROCm SMI and Linux driver files where available. On Windows, builds with ADLX can read additional board sensors.

## Check a workload

```sh
ai-z dmon -s pucmfb -c 5 -d 1
```

Start this command while the workload is running. Compare the same GPU index across samples. Press **3** in the dashboard to browse its DMON history, or **F5** to inspect [GPU processes](../processes.md).

| Columns | What to check |
| --- | --- |
| `util`, `mem`, `vram` | GPU activity, memory controller activity and occupied VRAM. High occupancy alone tells you little about transfer rates. |
| `gtemp`, `hot`, `mtemp` | GPU, junction and memory temperatures. The hottest point can be warmer than the GPU reading. |
| `fan`, `rpm` | Fan control percentage and measured speed. Some boards report only one. |
| `pclk`, `mclk`, `pstate` | GPU clock, memory clock and current performance state or policy. |
| `pwr`, `limit` | Power draw and the configured power limit in watts. |
| `vid`, `enc`, `dec` | Some cards report combined video activity. Separate encode and decode values require separate counters. |

## Investigate a clock drop

```sh
ai-z dmon -s cpvhx -c 5 -d 1 --csv
```

If `throt` is set, compare the clock drop with temperature and power. On Linux, group `h` can show cumulative firmware counters. For example, if `samples` rises by 1000 and `ppt` rises by 150, the package power limit applied during 15% of samples. Skip intervals that include a counter reset.

See [AMD on Linux](../amd-linux.md) for collector fallback, JSON fields, Python attributes and ROCm benchmarks. The [PCIe guide](../custom-views/index.md#pcie-readings) explains combined and estimated traffic readings.
