# Monitoring

Run `ai-z` alongside a workload. Start with **System Overview** to see what is busy, then switch to **Timelines** to see when it changed.

[![System Overview with simulated GPU, CPU and disk timelines on the left and DMON samples above the top GPU processes on the right](../screenshots/overview.png)](../screenshots/overview.png)

## Choose a dashboard

| Key | View | When to use it |
| --- | --- | --- |
| **1** | System Overview | Compare GPU, CPU and disk activity with PCIe traffic and see which processes use the GPU most. |
| **2** | Timelines | Compare GPU usage and shader activity over time. Press **T** for saved charts. |
| **3** | DMON | Follow GPU samples over time. Use **←** and **→** for columns and **↑** and **↓** for history. |
| **4** | Custom | Choose H. Bars or an installed [custom view](custom-views/index.md). Set the default under **F4 → Appearance**. |
| **6** | LLM | Follow generation and prefill rates, KV cache usage, queue depth and latency for one server. |
| **7** | Memory Map | Compare RAM and VRAM with model allocations, KV cache and layer placement. |

**F2** opens [Hardware](hardware.md), **F3** opens [Benchmarks](benchmarks.md), **F4** opens Config and **F5** opens [Processes](processes.md). Use **Esc** to back out of a panel.

On a multi-GPU machine, press **Tab** to choose a device. Go to **2** for its history, **3** for the sample table or **F5** to see its processes. Press **Tab** until **All GPUs** appears to clear the selection. [See the controls for each view](custom-views/index.md#follow-one-gpu).

## Compare live bars and timelines

Each device has a box of readings on the left. Follow a reading to the right to see its timeline. Use **↑** and **↓** to choose a device and **Enter** to collapse or expand it. While live, **←** collapses and **→** expands.

Select H. Bars in Custom (**4**) and press **M** to switch CPU meter modes. Timelines and H. Bars share the preset, GPU selection and collapsed boxes. In H. Bars, look under **CPU** for RAM and **I/O** for disk and network traffic. The **Scale** column shows the value that fills each bar. Disk reads and writes share one scale. Network receive and transmit rates share another.

In Timelines, press **Space** to pause the display, then **←** or **→** to inspect one poll across all charts. Sampling continues. Press **Space** again to catch up. Use `[` and `]` to change the visible duration and **0** to reset.

The opening **Activity** preset compares GPU usage with **SM** activity on supported NVIDIA devices. **SM N/A** means the driver has no separate reading. In Timelines, GPUs share the top half. **CPU** and **I/O** split the lower half so you can match a drop in GPU usage to a spike in disk reads or writes. To include network histories, press **V**, enable **Net RX** and **Net TX**, then press **S**. Four GPUs fill the first page at 80×24. Use **Page Down** for CPU, I/O and additional devices.

Press **T** once for your saved charts. Further presses cycle through [Inference, Training and Thermal](custom-views/index.md#inspect-a-change) and back to **Activity**.

In Timelines, the red part of each CPU bar extends from overall usage to **Hottest Core**. A tall red segment can reveal one saturated thread on an otherwise idle machine. Switch to H. Bars to find the busy logical CPU.

On a GPU **Usage** timeline, red extends the bar to the **PCIe** percentage when link traffic is higher than GPU usage. Look for tall red spikes as GPU usage drops. Press **Space** and move the cursor over a spike in **Activity** to check RX, TX and the link speed. These spikes can help you investigate whether transfers are holding up the workload. See [how AI-Z calculates PCIe load](custom-views/index.md#inspect-a-change).

For GPUs, enable VRAM and memory activity in **V**. A model can keep most VRAM allocated while its memory controller sits idle. A gap means AI-Z has no sample for that interval. A zero means it measured no activity.

## Monitor LLM inference

1. Start Radiance, vLLM, llama.cpp or Ollama under your Linux account. AI-Z looks for servers about every five seconds. Run `ai-z --debug` for simulated readings.
2. Press **6** or uppercase **L** to open **LLM**. Use **←** and **→** to switch servers, **Space** to pause the display and **↑** or **↓** to scroll. Press **V** to edit inference sources and **S** to save.
3. Send a request that takes several seconds. **Prefill** shows prompt processing and **Generation** shows output tokens per second across requests on the selected server. Compare both with the local GPU readings. **Tab** changes the GPU selection independently. For a remote server, the GPU readings still describe the machine running AI-Z.

Each chart scrolls one whole column at a time. The newest column can still change as readings arrive. **Peak** covers the time shown under **History**. The throughput scale grows in steps and stays put when an old peak scrolls away.

**KV cache** shows how much of the engine's cache is occupied. Radiance also reports maximum cache capacity in tokens and GiB per GPU. **Context limit** is the model's maximum sequence length. **Prefix hits** measures how often the server reuses cached work. **Draft accepted** shows the fraction of proposed speculative tokens that the model accepted.

**Latency** shows the server's cumulative means for time to first token, inter-token delay, queue wait and end-to-end request duration. Compare a growing queue with cache usage and the preemption count. The totals and means cover the server's reporting period, including requests before AI-Z started. A dash means the source has no reading.

Ollama provides loaded model information only. To connect to a container with a published port or a remote server, use a trusted base URL. On Linux, enter it under **F4 → Inference** and press **S** to save. In the Windows desktop app, open **Inference**, enter the URL in **Inference endpoint** and select **Connect**. See [inference sources and logs](custom-views/index.md#llm-inference) for endpoints and counters.

## Inspect model memory

Press **7** in the Linux dashboard. Try `ai-z --debug` to watch a simulated model unload and reload. **←** and **→** select a server, **Space** pauses the display and **↑** and **↓** scroll. Memory Map and LLM share the server selection and pause state.

**Local RAM / VRAM** follows the machine running AI-Z. **Tab** filters its GPU rows. For a detected local server, the **PID** column shows resident RAM and per-GPU VRAM where available. A dash means the reading is unavailable. Separate worker processes have their own PIDs.

When Radiance exports fleet metrics, **Model memory** shows each model's VRAM per GPU, weights read directly from host memory, serving or parking status, and load and unload counts. The bars share a scale across models. KV capacity is a separate limit.

For llama.cpp, start `llama-server` with `--log-file llama.log`. Add `--verbose` to request individual layer assignments. Press **V** to check **Read inference logs** or set **Inference log path**, then **S** to save. See [settings and logs](custom-views/index.md#settings-and-logs) for discovery limits.

- **Logged buffers** compares weights, KV cache, compute and output buffers on one scale. Backend names come from the server. A mapped file can occupy less resident RAM than its logged size. The KV percentage measures occupancy when the engine reports it. Context counts active slot tokens separately.
- **Layer placement** groups consecutive layer numbers by device. With only an offload count, the view shows that count alone.
- **Recent log events** shows up to 16 reports, newest first. Recognized load, sleep and unload messages clear the previous map. A saved log reflects the last reported state. If the initial scan misses startup, open AI-Z before loading the model.

## Change settings

Press **V** to configure the current view. For example, add disk reads and GPU activity to Timelines while keeping H. Bars focused on CPU cores. Use the arrows and Space to edit, Tab to switch sections and **S** to save. **Esc** cancels.

Use **F4** for shared settings in the Linux dashboard. Set the refresh interval (200–5,000 ms) and history length (1–4,096 samples), preview [terminal themes](custom-views/index.md#choose-a-terminal-theme), change temperature units, or choose English or Simplified Chinese. At the default 500 ms interval, 120 samples cover about one minute. GPU polling runs every 500 ms independently of redraws. A redraw can show the last reading again without adding it to history.
