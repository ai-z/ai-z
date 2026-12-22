# Monitoring

Run `ai-z` alongside a workload. Start with **System Overview** to see what is busy, then switch to **Timelines** to see when it changed.

[![System Overview in the Colorful theme with simulated llama.cpp activity, CPU history, memory, I/O and processes](../screenshots/overview.png)](../screenshots/overview.png)

## Choose a dashboard

| Key | View | When to use it |
| --- | --- | --- |
| **1** | System Overview | See CPU history, memory, I/O, top processes and detected model servers together. |
| **2** | Timelines | Line up changes in CPU, GPU, PCIe traffic and token generation over time. |
| **3** | H. Bars | Compare logical CPU threads, GPU utilization and memory at a glance. Use Page Up and Page Down for large systems. |
| **4** | Custom | Open your selected [custom view](custom-views/index.md). Press **4** again to choose a preset or **5** to cycle. |

**F2** opens [Hardware](hardware.md), **F3** opens [Benchmarks](benchmarks.md), **F4** opens Config and **F5** opens [Processes](processes.md). Use **Esc** to back out of a panel.

## Read a timeline

Look at **Hottest Core** alongside the CPU average. One thread can be saturated on a machine that appears mostly idle. Switch to H. Bars to find the busy logical CPU.

For GPUs, enable VRAM and memory activity in **V**. A model can keep most VRAM allocated while its memory controller sits idle. A gap means AI-Z has no sample for that interval. A zero means it measured no activity.

## Monitor LLM inference

1. Start a local llama.cpp, vLLM or Ollama server under your Linux account. AI-Z checks for servers approximately every five seconds. To try a simulated llama.cpp server, run `ai-z --debug`.
2. Open System Overview or Timelines. Send a request long enough to span several samples. **Generation** shows total output tokens per second across active requests. **Last** can still show the speed of a short completed request when timing data is available.
3. Compare the generation rate with GPU activity. Check queued requests and KV cache usage when the server exposes them. Open Processes and search for the model to inspect a matched local PID.

Ollama provides loaded model information only. On Windows, for containers with published ports or for a remote server, enter a trusted base URL under **F4 → Inference** and save with **S**. See [inference sources and logs](custom-views/index.md#llm-inference) for endpoints and counters.

## Change settings

Press **V** to configure the current view. For example, add disk reads and GPU activity to Timelines while keeping H. Bars focused on CPU cores. Use the arrows and Space to edit, Tab to switch sections and **S** to save. **Esc** cancels.

Use **F4** for settings shared across the app. Set the sampling interval and history length, pick Classic or Colorful, switch temperature units, or choose English or Simplified Chinese. At the default 500 ms interval, 120 samples cover about one minute. Some sources, including model servers, update on their own schedule.
