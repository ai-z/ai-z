# Monitoring

Run `ai-z` alongside a workload. Start with **System Overview** to see what is busy, then switch to **Timelines** to see when it changed.

[![System Overview in the Colorful theme with simulated llama.cpp activity, CPU history, memory, I/O and processes](../screenshots/overview.png)](../screenshots/overview.png)

## Choose a dashboard

| Key | View | When to use it |
| --- | --- | --- |
| **1** | System Overview | Compare GPU load and free VRAM alongside model servers, CPU history, memory, I/O and top processes. |
| **2** | Timelines | Compare GPU usage and shader activity over time. Press **T** for saved charts. |
| **3** | H. Bars | See live bars in the same device boxes as Timelines. Press **M** for the busiest cores or a compact summary. |
| **4** | Custom | Open your selected [custom view](custom-views/index.md). Press **4** again to choose a preset or **5** to cycle. |

**F2** opens [Hardware](hardware.md), **F3** opens [Benchmarks](benchmarks.md), **F4** opens Config and **F5** opens [Processes](processes.md). Use **Esc** to back out of a panel.

On a multi-GPU machine, press **Tab** to choose a device. Go to **2** for its history, **3** for detailed meters or **F5** to see its processes. Press **Tab** until **All GPUs** appears to clear the selection. [See the controls for each view](custom-views/index.md#follow-one-gpu).

## Compare live bars and timelines

Each device has a box of readings on the left. Follow a reading to the right to see its timeline. Use **↑** and **↓** to choose a device and **Enter** to collapse or expand it. While live, **←** collapses and **→** expands.

Switch between **2** for history and **3** for live bars. Both views keep your preset, GPU selection and collapsed boxes. In H. Bars, look under **CPU** for RAM and **I/O** for disk and network traffic. The **Scale** column shows the value that fills each bar. Disk reads and writes share one scale. Network receive and transmit rates share another.

In Timelines, press **Space** to pause the display, then **←** or **→** to inspect one poll across all charts. Sampling continues. Press **Space** again to catch up. Use `[` and `]` to change the visible duration and **0** to reset.

The opening **Activity** preset compares GPU usage with **SM** activity on supported NVIDIA devices. **SM N/A** means the driver has no separate reading. In Timelines, GPUs share the top half. **CPU** and **I/O** split the lower half so you can match a drop in GPU usage to a spike in disk reads or writes. To include network histories, press **V**, enable **Net RX** and **Net TX**, then press **S**. Four GPUs fill the first page at 80×24. Use **Page Down** for CPU, I/O and additional devices.

Press **T** once for your saved charts. Further presses cycle through [Inference, Training and Thermal](custom-views/index.md#inspect-a-change) and back to **Activity**.

In Timelines, the red part of each CPU bar extends from overall usage to **Hottest Core**. A tall red segment can reveal one saturated thread on an otherwise idle machine. Switch to H. Bars to find the busy logical CPU.

For GPUs, enable VRAM and memory activity in **V**. A model can keep most VRAM allocated while its memory controller sits idle. A gap means AI-Z has no sample for that interval. A zero means it measured no activity.

## Monitor LLM inference

1. Start a local llama.cpp, vLLM or Ollama server under your Linux account. AI-Z checks for servers approximately every five seconds. To try a simulated llama.cpp server, run `ai-z --debug`.
2. Open System Overview or Timelines. Send a request long enough to span several samples. **Generation** shows total output tokens per second across active requests. **Last** can still show the speed of a short completed request when timing data is available.
3. Compare the generation rate with GPU activity. Check queued requests and KV cache usage when the server exposes them. Open Processes and search for the model to inspect a matched local PID.

Ollama provides loaded model information only. On Windows, for containers with published ports or for a remote server, enter a trusted base URL under **F4 → Inference** and save with **S**. See [inference sources and logs](custom-views/index.md#llm-inference) for endpoints and counters.

## Change settings

Press **V** to configure the current view. For example, add disk reads and GPU activity to Timelines while keeping H. Bars focused on CPU cores. Use the arrows and Space to edit, Tab to switch sections and **S** to save. **Esc** cancels.

Use **F4** for settings shared across the app. Set the sampling interval and history length, pick Classic or Colorful, switch temperature units, or choose English or Simplified Chinese. At the default 500 ms interval, 120 samples cover about one minute. Some sources, including model servers, update on their own schedule.
