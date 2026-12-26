# Processes

Press **F5** or **P** from a dashboard to find out which program is using a GPU. AI-Z starts with GPU processes sorted by VRAM usage.

## Find a workload

1. On multi-GPU systems, **Tab** cycles between all GPUs and individual devices. The selection is shared with System Overview, Timelines, DMON and H. Bars. Press **G** to clear the device selection and include CPU processes, especially when a job has started but has yet to allocate GPU memory.
2. Press **/** and type a PID, process name, command fragment, inference engine or model. Press **Enter** to keep the filter.
3. Select a row with the arrows or Page Up and Page Down. Press **P** to pin its PID at the top of the matching rows. Press **P** again to unpin it.

**Space** freezes the displayed process sample. You can still sort, search and browse details. The programs continue running. Press **Space** again to resume updates.

## Sort the table

| Key | Sort by | Useful for |
| --- | --- | --- |
| **1** | Name | Finding related workers |
| **2** | CPU | Locating a busy host process |
| **3** | GPU | Finding active compute or rendering |
| **4** | RAM | Tracking host memory |
| **5** | VRAM | Identifying large device allocations |

Press the same key again to reverse the order. Filtering applies to pinned rows too.

## Inspect a process

Press **Enter** on a selected row. Details appear beside the table on wide terminals or below the row on smaller screens. Use **←** and **→** to read long commands. The history covers recent samples collected on this page. When a local inference server matches the PID, details can include the engine, model, token rate and context.

[![A simulated llama.cpp process with its GPU history, token rate, context usage and command line](../screenshots/processes.png)](../screenshots/processes.png)

**Esc** closes details, then clears a filter, then returns to System Overview. Command lines can contain private paths or tokens. Check them before sharing a screenshot.

## Interpret multi-GPU rows

One PID can appear once per GPU. Its CPU and RAM figures describe the same process on every row, so count them once. The summary counts distinct PIDs and uses device readings for VRAM. Drivers can share allocations and limit per-process counters.

On [AMD GPUs under Linux](amd-linux.md#processes), widen the terminal to see GTT, the system memory mapped for GPU use. GPU activity can take two samples to appear.
