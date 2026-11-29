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

The GPU Fleet preset includes memory activity (`gpu.memory.activity`, distinct from VRAM occupancy), encoder and decoder load (`gpu.encoder.usage`, `gpu.decoder.usage`), memory clock (`gpu.memory.clock`, MHz), and live PCIe throughput (`gpu.pcie.rx`, `gpu.pcie.tx`, MB/s). All six support `value` and `timeline`; the three percentages also support `bar`. Inside a `gpus` repeat each widget reads its own adapter. Unsupported readings show `N/A`.

Live PCIe throughput is available on supported NVIDIA GPUs via NVML and on supported Intel GPUs on Linux via Level Zero Sysman. Intel support requires a build with Level Zero headers (`libze-dev` on Ubuntu without vcpkg) and an installed Intel Level Zero driver. On systems where Intel's counters are root-only (such as the Arc Pro B60 with the Xe driver), run a trusted AI-Z build explicitly with `sudo`. From the repository root, for example:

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
