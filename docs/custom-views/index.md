# Custom views

Press `4` in AI-Z to open your selected dashboard. Press `5` to cycle through dashboards without changing your selection.

## Preview and import

1. Press `F4` and tab to **Custom View**.
2. Highlight a view and press `4` to preview. Use `Left` and `Right` to browse, `Enter` to select, or `Esc` to return without selecting. Press `S` in Config to remember your selection.
3. To add a view, press `I` in the picker and paste a local JSON path or a direct HTTPS link, such as a GitHub **Raw** URL. AI-Z validates the file and saves a local copy. It works offline after import.

## Make a dashboard

Save this as `dashboard.json`:

```json
{
  "version": 1,
  "title": "CPU and Memory",
  "layout": {
    "type": "column",
    "children": [
      { "type": "timeline", "label": "CPU load", "metric": "cpu.usage" },
      { "type": "bar", "label": "RAM used", "metric": "ram.usage" }
    ]
  }
}
```

Run `ai-z --view dashboard.json` to preview without importing it. Add `--debug` to use simulated telemetry. To share the view, send the JSON file or host it at a direct HTTPS URL.

GPU Fleet shows memory controller activity (`gpu.memory.activity`) separately from VRAM occupancy. It also shows memory clock (`gpu.memory.clock`, MHz) and PCIe throughput (`gpu.pcie.rx`, `gpu.pcie.tx`, MB/s). Each supports `value` and `timeline`. Memory activity also supports `bar`.

## Video activity

Add `{ "type": "gpuVideoBars" }` to a dashboard for the same video bars as GPU Fleet. Each adapter in a `gpus` repeat chooses its own display. Outside a repeat the widget uses the first GPU.

- A Radeon reporting only combined video activity gets one **Video (VCN)** bar, including when idle at 0%.
- GPUs reporting separate utilization, such as supported NVIDIA cards, keep **Encoder** and **Decoder** bars. Unavailable readings show `N/A`.

To request a particular counter, use `gpu.encoder.usage`, `gpu.decoder.usage` or `gpu.video.activity` with `value`, `bar` or `timeline`. AI-Z never copies the combined reading into the individual counters. In H. Bars and Timelines, enabling either encoder or decoder displays the available combined reading on these Radeon cards.

## GPU board sensors

Open **GPU Fleet** or run `./build/ai-z --view examples/views/gpu-fleet.json` from the repository root. Scroll down to **Board sensors**. Every metric works inside a `gpus` repeat. A missing sample leaves a gap in its timeline. An idle reading of zero is still plotted.

| Metric | Widgets | Meaning |
| --- | --- | --- |
| `gpu.clock` | `value` | Graphics clock in MHz |
| `gpu.temperature.hotspot`, `gpu.temperature.memory` | `value`, `timeline` | Junction and VRAM temperatures in °C |
| `gpu.power.limit` | `value` | Current power cap in watts |
| `gpu.voltage` | `value`, `timeline` | Graphics voltage in mV |
| `gpu.fan.rpm` | `value`, `timeline` | Fan speed in RPM |
| `gpu.fan.usage` | `value`, `timeline`, `bar` | PWM duty in percent |
| `gpu.gtt.used` | `value`, `timeline` | System memory used through the GPU's Graphics Translation Table, in GiB |
| `gpu.gtt.total` | `value` | GTT capacity in GiB |
| `gpu.video.activity` | `value`, `timeline`, `bar` | Combined multimedia engine activity in percent |
| `gpu.throttled` | `value` | Whether the firmware reports any throttle flag |
| `gpu.ecc.correctable`, `gpu.ecc.uncorrectable`, `gpu.ecc.deferred` | `value` | Reported ECC error counts |

On Linux, AMD SMI supplies device ECC totals when available. The sysfs fallback covers the memory controller. A throttle flag can have several causes, so it alone cannot establish overheating. Press **F5** for per-process graphics and compute activity, VRAM and GTT. See [AMD support on Linux](../amd-linux.md) for details.

## PCIe readings

GPU Fleet shows the negotiated link and traffic for each adapter. For example, a Gen4 x16 link has a theoretical capacity of 31.5 GB/s in each direction. The link can stay at that speed while the GPU transfers no data.

| Metric | Widgets | Meaning |
| --- | --- | --- |
| `gpu.pcie.link` | `value` | Current generation and lane count, such as Gen4 x16 |
| `gpu.pcie.capacity` | `value` | Theoretical GB/s in each direction at the current link speed |
| `gpu.pcie.rx`, `gpu.pcie.tx` | `value`, `timeline` | Traffic received and sent by the GPU in MB/s |
| `gpu.pcie.total` | `value`, `timeline` | Traffic in both directions combined, in GB/s |
| `gpu.pcie.status` | `value` | Available counters, estimate status or reason traffic is unavailable |

On Linux, AI-Z prefers the AMD GPU firmware's link reading and falls back to the PCI device's current speed and width. In a VM the two can differ. The traffic fields depend on the driver and card.

- **Estimated RX/TX** uses the Linux [`pcie_bw` counters](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw). AI-Z multiplies one second of packet counts by the maximum payload size. Small packets can cause an overestimate.
- **Combined only** means the firmware reports instantaneous bandwidth in whole GB/s. Use `gpu.pcie.total` on these Instinct GPUs. RX and TX stay `N/A`.
- **No traffic counters** means AI-Z found no supported readings, as on the Radeon AI PRO R9700 with `gpu_metrics` v1.3 and no `pcie_bw`. The link and capacity can still appear.

The RX and TX widgets retain AI-Z's existing MB/s convention of 1,048,576 bytes per MB. Capacity and total use decimal GB/s. AI-Z converts RX and TX to decimal GB/s when summing them.

In Timelines and H. Bars, enabling either PCIe direction also shows the combined rate or diagnostic for adapters without separate counters. Directional totals include only GPUs reporting separate RX and TX.

Supported NVIDIA GPUs use NVML and supported Intel GPUs on Linux use Level Zero Sysman. Intel support requires a build with Level Zero headers (`libze-dev` on Ubuntu without vcpkg) and an installed Intel Level Zero driver. On systems where Intel's counters are root-only (such as the Arc Pro B60 with the Xe driver), run a trusted AI-Z build explicitly with `sudo`. From the repository root, for example:

```sh
sudo ./build/ai-z --view examples/views/gpu-fleet.json
```

No separate service or `xpu-smi` installation is required. AI-Z does not elevate itself; if the counters cannot be read, the widgets show `N/A`.

## Presets and schema

- [Compute Grid](../../examples/views/compute-grid.json): CPU, RAM, GPU, and power timelines.
- [GPU Fleet](../../examples/views/gpu-fleet.json): one card per GPU.
- [System Overview](../../examples/views/system-overview.json): CPU, memory, I/O, and top processes.
- [Compact Meters](../../examples/views/compact-meters.json): per-core bars and a short GPU summary.

Keep the [JSON schema](../../examples/views/view.schema.json) next to a downloaded preset to get editor validation. If you use an LLM to draft a view, give it the schema and the [AI-Z custom-view skill](https://github.com/ai-z/ai-z/blob/master/.github/skills/ai-z-custom-views/SKILL.md).
