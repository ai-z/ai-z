# Hardware

Open **F2** or **W** to inspect the machine before comparing results. You can also print the hardware report directly.

```sh
ai-z --hardware
```

## Inspect a device

Hardware opens in **Details** by default, including fields marked unavailable. Press **D** to switch to **Summary** and again to return to **Details**.

Use **↑** and **↓** to navigate and **←** and **→** to move between columns on wide screens. **Space** or **Enter** collapses a section. **R** refreshes the probe.

Check CPU physical and logical core counts, cache sizes and instruction sets. For a GPU, start with the model, VRAM, driver and PCI address. On multi-GPU machines the PCI address helps identify the same device across tools. A device's index can differ between backends.

## GPU specifications

For live readings and driver requirements, see [Intel GPUs](gpus/intel.md), [AMD GPUs](gpus/amd.md) and [NVIDIA GPUs](gpus/nvidia.md).

Supported NVIDIA drivers can expose architecture, maximum clocks, memory bus width, L2 cache and PCIe link limits. Some desktop GeForce RTX models also show Tensor Core and RT Core generations, memory type and AV1 support. Fields depend on the model and what the driver reports.

On Linux, AMD cards can show the GPU architecture (such as `gfx1201`), compute units, VRAM type and vendor, bus width, L2 and L3 caches, clock limits, power limits, PCIe speeds, VBIOS and AV1 support. AI-Z uses the AMD driver and, when available, AMD SMI. On Windows, ADLX can supply the architecture, driver version, memory type, peak bandwidth, PCIe link and VBIOS. The fields depend on the card, driver and permissions.

Intel GPU details can include the Sysman model and driver, tile and execution unit counts, memory bus width and channels, maximum GPU, media and memory clocks, and current and maximum PCIe links. AI-Z matches these readings by PCI address.

On Linux with the `i915` driver, Hardware also reads the adapter’s execution unit, slice and subslice counts, engine classes, graphics clock limits and memory regions directly from DRM and sysfs. An integrated GPU can report **Shared system RAM**. The amount available to applications varies.

| Reading | How to interpret it |
| --- | --- |
| Current PCIe link | Negotiated generation and lane count. Check again during a transfer if the link slows down at idle. |
| Maximum PCIe link | Driver-reported limits. Slot wiring and the rest of the system can limit the current link. |
| Peak bandwidth (est.) | Theoretical value based on memory specifications. Compare it with effective [VRAM bandwidth](methodology.md#vram-bandwidth). |
| AI capabilities | Native Tensor Core input formats when known. The benchmark kernels use a different instruction mix. |
| Emulated tests | Successful tests that used emulation on this GPU in the current session. |

## Missing readings

An unavailable sensor can reflect the driver, permissions or the build. Compare `ai-z --snapshot` with the [DMON sensors](custom-views/index.md#gpu-board-sensors) and the [AMD Linux guide](amd-linux.md). For Windows graphics diagnostics, see the [CLI reference](cli.md#windows-diagnostics).

A detected NPU can appear in the hardware report even when there is no corresponding benchmark. The benchmark comparison covers CPUs and GPUs.
