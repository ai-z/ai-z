# NVIDIA GPUs

AI-Z loads the NVIDIA Management Library (NVML) from the installed driver. Press **F2** to check the model, driver and PCI address. Use the PCI address to match the card across tools if GPU numbering differs.

## Compare utilization and memory

```sh
ai-z dmon -s pucmt -c 5 -d 1
```

| Columns | What to check |
| --- | --- |
| `util`, `sm` | GPU busy time and activity across streaming multiprocessors. A busy GPU can still leave many multiprocessors idle. |
| `mem`, `vram` | Memory controller activity and the percentage of VRAM occupied. A loaded model can occupy memory between requests. |
| `used`, `total` | Occupied and total VRAM in MiB. Use **F5** to see [GPU processes](../processes.md). |
| `enc`, `dec` | Video encoder and decoder activity. |
| `pclk`, `mclk` | Current core and memory clocks in MHz. |
| `rxpci`, `txpci` | Traffic received and sent by the GPU over PCIe in MiB/s. |

## Check power and clock limits

```sh
ai-z dmon -s pcbrvfla -c 5 -d 1 --csv
```

Compare `pwr` with `limit` and watch `pclk` and `gtemp`. Group `r` reports cumulative time in nanoseconds under clock limits. If `pwrcap` increases by 250,000,000 over one second, the power limit applied for 250 ms. Thermal counters may overlap, so avoid summing them. Skip intervals with a counter reset.

For energy consumption, subtract two `energy` readings for the same GPU and divide by 1000 to get joules. Compare `avgpwr` and `instpwr` to see how a short spike affects the average.

The driver and GPU model determine which [DMON groups](../cli.md#gpu-monitoring) return values. A dash means a missing reading. In the dashboard, press **3** then **V** to see which columns have reported values.
