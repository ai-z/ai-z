# Run benchmarks

On Windows 11, open **Benchmarks** in the experimental GUI to run the suite or load a saved AI-Z HTML report. On Windows and Linux, `ai-z benchmark` writes the results table to stdout and progress to stderr. The keyboard instructions below apply to the Linux dashboard.

Press **F3** or **B** on a dashboard to compare measurements by device and backend. Each row represents a workload. Each GPU column uses a compute API such as Intel oneAPI (Level Zero), CUDA, [ROCm (HIP)](amd-linux.md#rocm-benchmarks), Vulkan or OpenCL.

The column headings and HTML results show the Level Zero API version, the ROCm release that supplied HIP and the Vulkan and OpenCL API versions advertised by each GPU. The **Hardware** page lists the system Vulkan loader and OpenCL platform versions, which can differ from the GPU values. On narrow screens, select a test to see its version in the status line. If AI-Z cannot verify a version, it shows just the backend name.

## Choose a category

The page opens on **Basic tests**. Use **↑/↓** in the left pane to choose a category. In the terminal, **Tab** switches between the category list and its results. **→** or **Enter** also moves from the list into the table. Narrow terminals show one pane at a time. On Windows, choose a category and select **Run benchmarks**.

| Category | Workloads |
| --- | --- |
| Basic tests | The original arithmetic, GEMM, VRAM, host-transfer and CPU tests. |
| Inference shapes | Synthetic decode, prefill, layer placement, quantized matrix-vector multiplication and KV attention on ROCm, oneAPI and OpenCL GPUs. ONNX Runtime adds four CPU projection tests. |
| Memory scaling | OpenCL GPU uploads and downloads at 4 KiB, 1 MiB and 64 MiB. Single-threaded CPU copies at 32 KiB, 1 MiB and 32 MiB per buffer count bytes read and written. |

## Compare resident and streamed weights

Run `ai-z benchmark --category inference` without loading a model. Press **D** in the dashboard to see microseconds per projection, layer chain or query. For actual tokens per second, use the [inference panel](monitoring.md#monitor-llm-inference).

**Decode** multiplies one token row by a weight matrix. **Prefill** reuses the same weights across 128 rows. The percentage in **100% kept** through **0% kept** is the share of a 4096 × 4096 FP32 matrix that stays on the GPU between passes. All eight tiles of 512 output columns are computed on the GPU. A fixed buffer limit simulates insufficient VRAM without filling the card.

| Weights kept | Resident weights | Upload per pass | GPU weight buffer |
| --- | --- | --- | --- |
| 100% | 64 MiB | 0 | 64 MiB |
| 75% | 48 MiB | 16 MiB | 56 MiB |
| 50% | 32 MiB | 32 MiB | 40 MiB |
| 25% | 16 MiB | 48 MiB | 24 MiB |
| 0% | 0 | 64 MiB | 8 MiB |
| Overlap | 0 | 64 MiB | 16 MiB |

Compare **0% kept** with **overlap**. The first uploads each tile from host memory and computes it before reusing the buffer. The second alternates two 8 MiB slots so the next upload can run during computation. Separate queues and events allow overlap. The driver and hardware determine whether it speeds up the pass. Weight streaming requires separate GPU memory.

### Compare GPU backends

On Linux, the **ROCm** column uses HIP kernels for decode, quantized GEMV and attention, and rocBLAS for prefill. The **oneAPI** column uses Intel Level Zero with SIMD16 reductions and eight-row tiles for FP32 prefill. Both use pinned host memory for streamed weights. HIP overlaps uploads on a separate stream. Level Zero uses a dedicated copy engine for overlap when available. The **OpenCL** column uses pageable host memory and serves as a portable baseline. Compare residency levels within one column to isolate transfer costs.

The three **FP16 prefill** rows use AMD rocBLAS or Intel XMX with FP16 inputs and FP32 accumulation. Each pass applies a 32 MiB matrix of 4096 × 4096 weights to 128 rows. **100%** keeps them resident, **0%** streams eight 4 MiB tiles through one slot and **dbl** alternates two slots. Compare these rows separately from FP32 because both the arithmetic and the transfer size change.

### Layer placement

Each test passes one vector through three distinct 4096 × 4096 FP32 matrices. **3 layers resident** keeps 192 MiB of weights on the GPU. **3 layers streamed** uploads a layer at a time into a 64 MiB buffer. **1 CPU + 2 GPU** and **2 CPU + 1 GPU** run the first one or two layers on one CPU thread, upload the resulting 16 KiB vector once and finish with resident GPU weights. The clock includes CPU work and the handoff. Compare GFLOPS for the same chain or divide the two times to measure the slowdown.

### Quantized weights and KV attention

- **INT4 GEMV** and **INT8 GEMV** multiply a 4096-element FP16 vector by a resident 4096 × 4096 matrix. The GPU unpacks signed weights, applies one FP32 scale per 32 weights and accumulates in FP32. GFLOPS counts two operations per weight. Unpacking and scaling take time but add no operations to the count.
- **KV attention** runs one query on a single 64-wide head at 4K, 16K, 32K and 128K tokens (1K = 1024). Timing covers scaled dot products, softmax and the weighted sum of values. Effective GB/s counts the resident FP32 keys and values once per query, or 2, 8, 16 and 64 MiB respectively.

After one warmup, the GPU tests above report the median of five passes timed on the host through GPU completion. Setup, initial resident uploads, readback and checks are outside timing. AI-Z checks both edges of every tile on sampled rows, all layer and GEMV outputs and every attention feature against CPU calculations. The smaller 1024 × 2048 GPU projections use device timestamps with resident inputs. CPU-only projections time ONNX Runtime calls at both matrix sizes.

## Run a single test

1. Choose **Basic tests**, press **Tab**, then pick a GPU and use **↑** or **↓** to select **VRAM Copy**. Use **←** or **→** to choose an available backend.
2. Press **Enter** to run the selected cell. Read the result in GB/s. Press **D** and check the detail line for the buffer size.
3. Move across the same row and run the next backend. Keep the device, workload and power settings the same for a useful comparison.

[![VRAM Copy on a GeForce RTX 4060 Ti with completed results for CUDA, Vulkan and OpenCL](../screenshots/benchmarks.png)](../screenshots/benchmarks.png)

Here, the three VRAM Copy results are from one run on one RTX 4060 Ti. The dots in the other rows mean those tests have yet to run.

For GPU arithmetic, matrix and VRAM tests, **D** also shows the batch size and timing spread. For example, `median of 5 x 12` means the result uses the middle time from five batches of twelve dispatches each. A large spread means the batches took different amounts of time. Check device load and clocks before comparing scores.

Press **Space** to expand or collapse a device. **D** reveals unavailable tests. A backend can be missing because of build options, the installed runtime, missing hardware features or an ambiguous device match.

## Choose the right test

| Question | Test | Unit |
| --- | --- | --- |
| How fast can the host feed the GPU and read data back? | Host to GPU and GPU to host | GB/s per direction |
| How quickly can a kernel move device memory? | VRAM Read, Write and Copy | GB/s |
| How fast is floating-point arithmetic at each precision? | FP16, FP32 and FP64 | TFLOPS for FP16 and FP32, GFLOPS for FP64 |
| How fast are packed integer dot products? | INT4 and INT8 | TOPS |
| How fast can the GPU multiply two dense matrices? | FP16 GEMM, BF16 GEMM and INT8 GEMM | TFLOPS for floating point, TOPS for INT8 |
| How fast can one CPU thread copy memory? | CPU memory bandwidth | GB/s |
| How quickly can ONNX Runtime multiply two CPU matrices? | ONNX FP32 MatMul | GFLOPS |

**An asterisk (\*) marks emulation.** For example, a backend may unpack INT4 values and operate on wider integers. Compare results with the same emulation status. [Under the hood](methodology.md) explains the timing, operation counts and verification.

## Intel GPUs and matrix tests

On a supported Intel GPU, **oneAPI** runs through the Level Zero driver. OpenCL and Vulkan remain independently selectable. Press **D** to see why a cell is unavailable. For example, a GPU sharing host memory skips the host-transfer test.

Choose a **GEMM** row to measure dense matrix multiplication. Intel uses subgroup matrix instructions (DPAS) when the driver advertises support. NVIDIA uses cuBLAS and AMD uses rocBLAS on Linux. Only the corresponding matrix rows need these optional BLAS libraries. The other FP16 and INT8 rows measure vector arithmetic and packed dots. Keep those results separate when comparing devices.

## Run the suite

`ai-z benchmark` shows progress as it detects hardware and runs each available basic test. Use `ai-z benchmark --category inference` or `ai-z benchmark --category memory` for an advanced suite. It prints the same results table as the Benchmarks page and returns to the shell. Use `ai-z benchmark > results.txt` to save just the table. If a measurement fails, the command prints its device, test and reason to stderr and exits with status 1. Unavailable tests are skipped.

On the Benchmarks page, press **1** to run the selected category, including those under collapsed devices. **Esc** stops the queue after the current test finishes. Benchmarks place load on the machine and can compete with training or inference. Pause other workloads when measuring a baseline.

Record the AI-Z build, driver, GPU, backend and power settings. Repeat the test after the device warms up. If results vary, check the temperature, clock and power readings in [Timelines](monitoring.md#compare-live-bars-and-timelines).

## Export an HTML report

Press **2** to export the results already collected in the selected category. This leaves unrun cells untouched. To run the basic suite from a shell and write a report, use

```sh
ai-z --bench-report
```

Open the HTML file at the printed path. The command-line report uses `n/a` for unavailable tests and `FAIL` with a reason for tests that ran unsuccessfully. Check the hardware information in the report before sharing it.
