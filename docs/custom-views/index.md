# Custom views

AI-Z starts on **System Overview**. Press `1` to return home, `2` for Timelines, `3` for DMON or `4` for Custom. A file passed with `--view` opens directly.

## Follow one GPU

On a multi-GPU system, press `Tab` to move from **All GPUs** through each device and back to **All GPUs**. The choice follows you across Overview, Timelines, DMON, H. Bars, LLM, Memory Map and **Processes** for this session. The selector appears only when there are at least two GPUs. Custom JSON dashboards keep their own device bindings.

| View | What changes when you select a GPU |
| --- | --- |
| `1` System Overview | Follow the same GPU in its timeline, DMON samples and process list. CPU and disk charts stay visible. |
| `2` Timelines | GPU charts use that adapter's samples. Host metrics and model servers keep their own identities. |
| `3` DMON | Filter the device list and sample history to the selected GPU. Its index stays the same. |
| `4` H. Bars | Select H. Bars in Custom to see live meters for all GPUs or one device. |
| `6` LLM · `7` Memory Map | Filter local GPU readings. The selected server and its logged backends stay the same. |
| `F5` Processes | The list opens filtered to that GPU. Press `G` to clear the device selection and include CPU processes. |

In **All GPUs**, **Total PCIe** sums the adapters reporting directional traffic. A combined RX+TX reading stays on its own row. A system-wide counter is labeled **System PCIe**.

## Inspect a change

**Timelines** opens on **Activity**. Each GPU has a box of readings on the left. Follow **Usage** and **SM** across to their histories on the right. Both charts use a 0–100% scale and the newest samples appear at the right edge. Each plotted value has a short line connecting it to the chart. Solid lines separate devices. Dashed lines separate charts within a device. In tight layouts, an underline separates adjacent plots so each keeps its full height.

The left column shows the current PCIe generation and lane count for each GPU. **RX** is traffic received by that GPU and **TX** is traffic it sends. A tilde (~) marks estimated rates. **RX+TX** appears when the driver reports only a combined rate. Pause and move the cursor to see the link and traffic at the selected poll. VRAM, temperature, power and clocks appear as space permits.

On each GPU **Usage** timeline, red extends the bar to **PCIe** load when that percentage is higher. For example, at 25% GPU usage and 80% PCIe load, the red segment runs from 25% to 80%. **Avg** and **Peak** still describe GPU usage. In compact boxes the PCIe percentage appears above the plot.

AI-Z compares the busier of RX and TX with the link's theoretical capacity in that direction at each poll. With only **RX+TX**, it divides the total by twice the one-way capacity. This gives a lower bound marked with `~`. The overlay needs both link capacity and traffic for that GPU. To hide it, press **V** in Timelines, turn off **Charts → PCIe on GPU usage** and press **S**. The separate RX and TX charts have their own switches.

**Usage** shows how busy the GPU is. On NVIDIA devices that expose [SM utilization](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html), **SM** shows the percentage of streaming multiprocessors that were busy. These are groups of shader cores. A workload can keep the GPU busy while using only a few of those groups. If the counter is unavailable, the box shows **SM N/A** and the usage chart gets the full height.

In the **CPU** box, **Usage** and **Hottest Core** share one timeline. The normal color shows overall usage. Red extends each bar to the busiest logical CPU's usage. At 25% overall and 80% on the busiest core, the red segment runs from 25% to 80%. The color change rounds to a terminal row. Pause and move the cursor to read both percentages at the same poll. The **RAM** row below the CPU readings shows used and total memory at the selected poll. When space allows, **Avg** and **Peak** show overall CPU usage statistics.

In **Activity**, GPUs share the top half of the chart area. **CPU** and **I/O** split the lower half. At 80×24 with one GPU, that gives GPU 10 rows, CPU 5 and I/O 5. If several GPUs need more room, each keeps enough space for its plots. Four expanded GPUs fill the first page at 80×24. Press `Page Down` to reach CPU and I/O together or to see additional model servers.

The **I/O** box shows **Disk Read** above **Disk Write**. Both histories use the same scale. A dot marks zero and a blank marks a missing sample. To add network histories, press `V`, enable **Net RX** and **Net TX**, then press `S`. Press `T` once from **Activity** to return to your **Saved** charts.

Select **H. Bars** in Custom (`4`) to see current readings in the same device boxes. The bars share a percentage ruler. For rates, temperatures and clocks, **Scale** gives the value at the right edge of each bar. A dotted track with no fill means zero. A missing reading shows **N/A** without a bar. H. Bars stays live while Timelines is paused.

In the **Activity** preset, the GPU box adds memory controller activity (**MCtrl**), encoder (**Enc**) and decoder (**Dec**) bars when the driver reports them and space allows. A single **Video** bar appears on devices that report combined video activity.

The **CPU** box groups overall usage, the hottest core, RAM and individual core meters. The RAM bar shows the percentage used. System Overview, Timelines and H. Bars show used and total RAM in decimal GB, based on the capacity reported by the operating system. The **I/O** box pairs disk reads with writes and network receive (**Net RX**) with transmit (**Net TX**). Each pair shares a scale based on the highest rate seen, so you can compare the two directions directly. Small rates appear in KB/s. With four GPUs at 80×24, press `Page Down` to reach CPU and I/O.

In either view, use `↑` and `↓` to select a device. Press `Enter` to collapse or expand its box. In live mode, `←` collapses and `→` expands. Each device keeps its own setting for this session, including when you change presets or filter GPUs. If a device is taller than the screen, the arrows scroll its metrics before moving to the next device. Page Up and Page Down move by page.

Press `Space` to freeze the display. Move `←` and `→` one poll at a time to compare the same instant across charts. The newest frozen sample is at `0s`. Press `Space` to return to live data. Sampling continues while you inspect the history.

- `[` zooms out and `]` zooms in through 30, 60 and 300 seconds. `0` returns to the duration set by the history length and sampling interval in **F4**. Zoom leaves the polling rate alone. Use `+` to sample faster or `-` to sample more slowly.
- H. Bars can show a meter for each logical CPU, including SMT threads. Press `V` and toggle **CPU usage** to show or hide the individual meters and the overall CPU bar together.
- In H. Bars, Page Up and Page Down move through logical CPUs first when the grid spans multiple pages. In terminals narrower than 42 columns, the grid uses the full width above the device boxes. Use the arrows to reach other devices.
- `M` in H. Bars cycles between all logical CPUs, up to four of the busiest, and a compact summary. Core IDs stay in hardware order.
- `T` cycles through the presets below. Timelines and H. Bars share the active preset, device focus and collapsed boxes. **Saved** uses each view's own settings. Press `V` then `S` to save the current view's settings and show **Saved**.

| Preset | What to compare |
| --- | --- |
| Activity (default) | GPU usage and SM activity, CPU usage and the hottest core, disk reads and writes, and live generation rates when enabled. H. Bars also shows VRAM, RAM and network activity. |
| Saved | Your configured charts, including optional clock, VRAM, power and temperature histories |
| Inference | Generation and prompt rates, queue depth when reported, GPU load, memory controller activity and power |
| Training | GPU load and PCIe traffic alongside CPU average, busiest core, RAM and disk reads |
| Thermal | GPU temperature, hotspot, power, clock speed and throttling when available |

The value beside each metric is the latest reading or the reading at the cursor. Taller boxes also show statistics and scale details when space permits. **Avg** covers the visible time range. **Peak** uses the peak interval set under **V → Charts**, ending at the right edge. Both ignore missing readings.

Each column covers a fixed time interval at the current zoom and terminal width. A reading can span several columns on a wide chart. When multiple polls share a column, the graph shows their maximum or average according to your settings. The newest column can change as readings arrive. A completed column keeps all its readings until it scrolls off the left edge. **Avg** and **Peak** use exact times even if the cutoff falls inside a column. The cursor always shows an individual poll. A baseline dot means zero, a gap means no reading and **N/A** marks unavailable data.

**Scale** shows the chart range when space permits. Percentages use 0–100%. Power uses the reported GPU power limit when available and otherwise starts at 0–300 W. The initial ranges for temperature, hotspot, core clock and memory clock are 0–100 °C, 0–125 °C, 0–3,000 MHz and 0–14,000 MHz. These ranges are display defaults. Switching to Fahrenheit changes the labels and keeps the same heights.

Rates and queue sizes use a range based on the highest reading seen for that series. Ranges grow in steps when needed and stay in place as peaks scroll away or you zoom.

## Configure this view

Press `V` at the top of a dashboard. Use the arrow keys to move and change values, Space to toggle a setting, and Tab to jump between sections. Wide terminals show a live preview beside the settings. Press `S` to save or `Esc` to discard your changes. Press `D` to restore the current view's defaults, then `S` to keep them.

**System Overview** shows GPU, CPU and disk timelines on the left. On the right, DMON adds a row per GPU at each poll. It shows GPU and VRAM usage, PCIe RX and TX (or a combined rate), power, temperature and core clock. Use **←** and **→** to reveal more columns. Below 72 columns the panels stack. Use **Page Down** to reach the lower panels. Overview stays live when you pause or zoom Timelines.

**Top GPU processes** shows up to four processes, or three in short terminals. Rows are ranked by GPU usage, then VRAM. If per-process GPU usage is unavailable, VRAM determines the order. Use `V` to toggle panels and individual DMON metrics or set the row count. In custom JSON, use `"sortBy": "gpu"` on a `processTable` for the same ranking.

Custom views get controls from their JSON layout. Give a row or column a title to let people hide its widgets together. A repeated layout shares its settings across all devices. Its column count is a maximum, so the layout can still stack on narrow terminals. AI-Z saves preferences in `config.ini` and leaves the JSON file unchanged. Each imported copy has its own preferences, even if two copies have the same title.

Press `F4` or `C` for app settings, including sampling, metric colors, temperature units, language and inference sources. An explicit `--lang` or `AI_Z_LANG` takes precedence over the saved language at startup.

To collect [Intel EU percentages](../gpus/intel.md#enable-eu-profiling), enable **Intel EU profiling** under **F4 → Sampling**, press **S** and restart AI-Z.

## Choose a terminal theme

Press `F4`, then Tab to jump to **Appearance → Color theme**. Press Space or the left and right arrows to preview each theme. Press `S` to save it across views or `Esc` to cancel.

**Tokyo Night** is the default. AI-Z keeps any theme you previously saved. For other dark palettes, try **Catppuccin Mocha**, **Gruvbox Dark**, **Nord** or **Dracula**. **Rosé Pine Dawn** has a light background. **Classic** and **Colorful** use your terminal's background.

[![H. Bars with the same simulated GPU readings in six terminal themes](../../screenshots/terminal-themes.png)](../../screenshots/terminal-themes.png)

## Use a coding assistant

See the [coding assistant guide](../assistants.md) for copyable requests to inspect telemetry, draft a dashboard or change preferences.

In the **Custom** menu or **Config** (`F4`), click **P Copy AI prompt** or press `P`. The Custom menu shows examples for designing dashboards. Paste the prompt into Codex, Claude Code, Copilot or another assistant with access to the same machine. Add a request such as

> Create a dashboard called Training with CPU history and a VRAM bar for each GPU. Validate it and make it my selected Custom view.

The prompt identifies the running executable and explains how to read its built-in guide. It contains no settings or telemetry. The assistant needs permission to run local commands and to write files for changes. After it installs a dashboard, open Custom with `4` and press `R` to refresh the list. Restart AI-Z after external changes to the config file.

If clipboard access is unavailable, run `ai-z --agent prompt` and copy the output. Use the same AI-Z executable you use for monitoring. Linux can use `wl-copy`, `xclip`, `xsel` or a terminal that accepts OSC 52 clipboard requests.

| Command | What it provides |
| --- | --- |
| `ai-z --agent guide` | A standalone `SKILL.md` with a working example. You can save it as `ai-z/SKILL.md` in an assistant's skills directory. |
| `ai-z --agent paths` | JSON with the config file and user views directory for this account. |
| `ai-z --agent defaults` | The default settings for this build. |
| `ai-z --agent schema` | The dashboard JSON schema and available metric IDs. |
| `ai-z --check-view FILE` | A dashboard validation result and a nonzero exit code for errors. |
| `ai-z --snapshot` | One JSON sample of the machine's telemetry. |

## Preview and import

Press `3` to open **DMON**. It lists GPU indices and names, then appends a timestamped row for each GPU at every poll. The newest readings appear at the bottom. **History (samples)** in `F4` controls how many polls AI-Z retains.

- Press `←` or `→` to scroll through metric columns. The time and GPU index stay in place. An arrow beside the column range indicates more metrics in that direction.
- Press `↑` or `↓` to review individual rows, or `Page Up` and `Page Down` to move by a screen. Return to the bottom to resume following live samples.
- Press `V` to choose individual metrics. Use `Tab` to jump between sections, `Space` to toggle a metric and `S` to save. The selection applies to the entire history.

In `V`, GPU metrics that have no readings appear in grey as `N/A` and cannot be toggled. Interactive DMON tables hide each column until a displayed GPU reports a value, including zero. With **All GPUs**, one GPU is enough. With a single GPU selected, only that card counts. A later gap shows `-` and leaves the control available for the session. Switching GPUs preserves your saved choices. The `ai-z dmon` command and CSV keep all requested columns.

DMON uses the same groups as [`ai-z dmon -s all`](../cli.md#gpu-monitoring). A dash (`-`) means unavailable. In JSON, use `{"type":"dmon","groups":"all"}` outside repeats. Replace `all` with group letters in display order. For example, `baxh` shows power, media, extra board and link sensors, and AMD throttle cycles.

[![Custom menu with H. Bars and three user dashboards on the left and example coding assistant prompts on the right](../../screenshots/custom-menu.png)](../../screenshots/custom-menu.png)

1. Press `4` to open the **Custom** menu. Use the arrow keys to highlight H. Bars or an installed view and press `Enter` to open it. If a view opens directly, press `4` again for the menu.
2. To preview a highlighted view, press `4`. Use `Left` and `Right` to browse, `Enter` to open a view or `Esc` to return to the menu.
3. To add a view, press `I` in Custom or the picker and paste a local JSON path or a direct HTTPS link, such as a GitHub **Raw** URL. AI-Z validates the file and saves a local copy. Press `Enter` to select the imported dashboard. It works offline after import.

Press `5` to cycle through dashboards. Opening or previewing a view leaves your default unchanged. To choose what `4` opens, go to **F4 → Appearance → Default custom view**. Use **←** or **→** to choose **Menu** (the default), **H. Bars** or an installed view. Press **S** to save. If the saved view is missing or invalid, AI-Z opens the menu.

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

A custom view can show memory controller activity (`gpu.memory.activity`) separately from VRAM occupancy. It can also show memory clock (`gpu.memory.clock`, MHz) and PCIe throughput (`gpu.pcie.rx`, `gpu.pcie.tx`, MiB/s). Each supports `value` and `timeline`. Memory activity also supports `bar`.

## LLM inference

**System Overview** (`1`) shows detected servers and **Timelines** (`2`) shows their generation rates. Use `V` to hide inference in either saved layout. System Overview scrolls so you can see all servers even on a small terminal. Run `./build/ai-z --debug` to try a simulated server without contacting any real ones.

The generation chart shows **server throughput** in tokens per second, summed across concurrent requests. The collector polls about once per second. A first sample, changed task set, missing counter or reset leaves a gap until a rate can be calculated. Idle llama.cpp slots show 0. A short request can finish between polls. Check **Last** for the completed request's reported speed.

### Finding servers

On Linux, AI-Z checks your processes every five seconds and matches listening sockets to supported inference servers. It connects to loopback addresses for local servers listening on loopback or all interfaces. Each server has its own history. Stopping a server removes its panel. Restarting it starts a fresh history.

| Engine | Readings |
| --- | --- |
| [llama.cpp](https://github.com/ggml-org/llama.cpp/blob/master/tools/server/README.md) | AI-Z samples `llama-server` at `/slots` for generation, active slots and, where supplied, prompt processing and context. With `--metrics`, `/metrics` also provides deferred requests and recent throughput gauges. |
| [vLLM](https://docs.vllm.ai/en/stable/usage/metrics/) | AI-Z reads `/metrics` for token rates, running and queued requests, KV cache utilization and mean time to first token (TTFT) for new observations in each interval. |
| Radiance | AI-Z reads `/metrics` for live decode and prefill counts and uses the scheduler's recent rates while establishing a baseline. Open [LLM](../monitoring.md#monitor-llm-inference) with **6** for cache capacity, prefix reuse, draft acceptance and latency. |
| [Ollama](https://docs.ollama.com/api/ps) | `ollama serve` exposes loaded models through `/api/ps`. This endpoint provides no live token counter, so the panel shows model information only. |
| Other Prometheus exporters | Enter a server URL and exact generation and/or prompt counter names. AI-Z sums the changes across label sets, then divides by elapsed time. Use cumulative token counts. |

### Settings and logs

On Linux, open **F4 → Inference**. Use the arrow keys to select a setting and Space or Enter to change it. Press Enter to apply text, Ctrl+U to clear it, Esc to cancel an edit and **S** to save the settings.

- **Monitoring** controls all inference polling. **Local discovery** controls the Linux process scan. Turn discovery off to monitor only a manual source.
- **Server URL** adds an HTTP(S) base URL such as `http://127.0.0.1:8000`. Use this for a published container port, a service under another user, or a remote host. Use a trusted endpoint. AI-Z makes read-only requests with short timeouts, bypasses proxies and follows no redirects. URLs with embedded credentials, queries or fragments are rejected. Authenticated endpoints are unsupported.
- **Read inference logs** enables llama.cpp timings and [Memory Map](../monitoring.md#inspect-model-memory) reports, plus the last pair of vLLM throughput averages. On Linux, AI-Z checks an open `--log-file`, redirected stderr/stdout regular files and the systemd journal for services. Journal access requires a readable journal and the optional `libsystemd.so.0` runtime. The initial search is limited to 512 matching journal entries or 128 KiB of file data. AI-Z keeps numeric readings, recognized backend names and model events. It leaves terminal and pipe output alone.
- **Inference log path** accepts a regular file with llama.cpp memory or timing reports or vLLM timings. Use it alone or with the server URL. For containers you can supply an exported log file. AI-Z does not access the Docker socket.
- **Generation counter** and **Prompt counter** map a manual Prometheus endpoint to the two live token rates. Leave these blank for built-in engines.

A custom dashboard controls presentation only. It cannot supply a server URL, select a local file or enable monitoring.

### Custom widgets

Add `{ "type": "inferencePanel" }` for the same panel as System Overview. It hides automatically when there are no sources. For a custom layout, use a `llms` repeat. Outside a repeat, `llm.*` reads the first server.

```json
{
  "version": 1,
  "title": "Inference",
  "layout": {
    "type": "repeat",
    "source": "llms",
    "item": {
      "type": "column",
      "children": [
        { "type": "value", "label": "Model", "metric": "llm.model" },
        { "type": "timeline", "label": "Generation", "metric": "llm.generation" },
        { "type": "value", "label": "Last prompt", "metric": "llm.lastPrompt" }
      ]
    }
  }
}
```

| Metric | Widgets | Meaning |
| --- | --- | --- |
| `llm.engine`, `llm.model`, `llm.source` | `value` | Server type, model name and available sources |
| `llm.generation`, `llm.prompt` | `value`, `timeline` | Output and prompt tokens per second during the sample interval |
| `llm.lastGeneration`, `llm.lastPrompt` | `value` | Most recent logged rates or llama.cpp throughput gauges in tok/s |
| `llm.active`, `llm.queued` | `value` | Running and waiting requests |
| `llm.ttft` | `value` | Mean time to first token in milliseconds for the latest interval |
| `llm.kv.usage` | `value`, `bar` | KV cache occupancy when reported by llama.cpp, or the mean across reporting vLLM engines |
| `llm.context.used`, `llm.context.size` | `value` | Tokens in the active llama.cpp slot buffers and their total capacity |

## Video activity

Add `{ "type": "gpuVideoBars" }` to a dashboard for adaptive video bars. Each adapter in a `gpus` repeat chooses its own display. Outside a repeat the widget uses the first GPU.

- A Radeon reporting only combined video activity gets one **Video (VCN)** bar, including when idle at 0%.
- GPUs reporting separate utilization, such as supported NVIDIA cards, keep **Encoder** and **Decoder** bars. Unavailable readings show `N/A`.

To request a particular counter, use `gpu.encoder.usage`, `gpu.decoder.usage` or `gpu.video.activity` with `value`, `bar` or `timeline`. AI-Z never copies the combined reading into the individual counters. In H. Bars and Timelines, enabling either encoder or decoder displays the available combined reading on these Radeon cards.

## GPU board sensors

Press `3` to open **DMON** or run `./build/ai-z --view examples/views/dmon.json` from the repository root. To display individual readings in your own layout, use the following metric IDs in a `gpus` repeat. Timelines preserve both gaps and measured zeros.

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
| `gpu.clients.usage` | `value`, `timeline`, `bar` | Busiest engine class across readable Intel DRM clients (%) |
| `gpu.compute.usage`, `gpu.render.usage`, `gpu.copy.usage`, `gpu.media.enhancement`, `gpu.3d.usage` | `value`, `timeline`, `bar` | Busiest reported engine or group in each class (%) |
| `gpu.eu.active`, `gpu.eu.stall`, `gpu.eu.idle` | `value`, `timeline`, `bar` | EU activity, stall and idle time (%) with profiling enabled |
| `gpu.memory.bandwidth` | `value`, `timeline`, `bar` | Read and write bandwidth as a percentage of peak |
| `gpu.memory.read`, `gpu.memory.write`, `gpu.xelink.rx`, `gpu.xelink.tx` | `value`, `timeline` | Memory and Xe Link throughput in MB/s |
| `gpu.temperature.board`, `gpu.temperature.regulator` | `value`, `timeline` | Board and voltage regulator temperatures in °C |
| `gpu.power.package` | `value`, `timeline` | GPU package power in W |
| `gpu.energy.package` | `value` | Cumulative package energy in mJ |
| `gpu.power.burst`, `gpu.power.peak` | `value` | Burst and peak power limits in W |
| `gpu.power.max_limit` | `value` | Maximum configurable card power limit in W |
| `gpu.vram.free` | `value` | Free video memory in GiB |
| `gpu.throttle.reason` | `value` | Reported GPU frequency limits |
| `gpu.memory.offline`, `gpu.ecc.enabled`, `gpu.health` | `value` | Offline memory page count, current ECC mode and device health |
| `gpu.throttled` | `value` | Whether the firmware reports any throttle flag |
| `gpu.ecc.correctable`, `gpu.ecc.uncorrectable`, `gpu.ecc.deferred` | `value` | Reported ECC error counts |

Intel uses Level Zero Sysman for device-wide engine activity. On Linux, the [DRM client fallback](../cli.md#gpu-monitoring) can miss activity from other users.

On Linux, AMD SMI supplies device ECC totals when available. The sysfs fallback covers the memory controller. A throttle flag can have several causes, so it alone cannot establish overheating. Press **F5** for per-process graphics and compute activity, VRAM and GTT. See [AMD support on Linux](../amd-linux.md) for details.

## PCIe readings

DMON shows the negotiated link and traffic for each adapter. For example, a Gen4 x16 link has a theoretical capacity of 31.5 GB/s in each direction. The link can stay at that speed while the GPU transfers no data.

| Metric | Widgets | Meaning |
| --- | --- | --- |
| `gpu.pcie.link` | `value` | Current generation and lane count, such as Gen4 x16 |
| `gpu.pcie.capacity` | `value` | Theoretical GB/s in each direction at the current link speed |
| `gpu.pcie.rx`, `gpu.pcie.tx` | `value`, `timeline` | Traffic received and sent by the GPU in MiB/s |
| `gpu.pcie.total` | `value`, `timeline` | Traffic in both directions combined, in GB/s |
| `gpu.pcie.status` | `value` | Available counters, estimate status or reason traffic is unavailable |

On Linux, AI-Z prefers the AMD GPU firmware's link reading and falls back to the PCI device's current speed and width. In a VM the two can differ. The traffic fields depend on the driver and card.

- **Estimated RX/TX** uses the Linux [`pcie_bw` counters](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw). AI-Z multiplies one second of packet counts by the maximum payload size. Small packets can cause an overestimate.
- **Combined only** means the firmware reports instantaneous bandwidth in whole GB/s. Use `gpu.pcie.total` on these Instinct GPUs. RX and TX stay `N/A`.
- **No traffic counters** means AI-Z found no supported readings, as on the Radeon AI PRO R9700 with `gpu_metrics` v1.3 and no `pcie_bw`. The link and capacity can still appear.

RX and TX use MiB/s (1,048,576 bytes per second). The numeric values are unchanged from older builds labeled MB/s. Capacity and total use decimal GB/s. AI-Z converts RX and TX to decimal GB/s before adding them.

In Timelines and H. Bars, enabling either PCIe direction also shows the combined rate or diagnostic for adapters without separate counters. Directional totals include only GPUs reporting separate RX and TX.

Supported NVIDIA GPUs use NVML and supported Intel GPUs on Linux use Level Zero Sysman. The 64-bit build includes the API declarations and loads the Intel Level Zero driver at runtime. On systems where Intel's counters are root-only (such as the Arc Pro B60 with the Xe driver), run a trusted AI-Z build explicitly with `sudo`. From the repository root, for example:

```sh
sudo ./build/ai-z --view examples/views/dmon.json
```

AI-Z reads these counters without a separate service or `xpu-smi`. If access is unavailable, `ai-z dmon` prints `-` and individual value widgets show `N/A`.

## Presets and schema

Download the [DMON example](../../examples/views/dmon.json) to edit the groups or add other widgets. System Overview stays on key `1`.

Keep the [JSON schema](../../examples/views/view.schema.json) next to a downloaded preset to get editor validation. If you use an LLM to draft a view, give it the schema and the [AI-Z custom-view skill](https://github.com/ai-z/ai-z/blob/main/.github/skills/ai-z-custom-views/SKILL.md).
