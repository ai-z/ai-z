# Run benchmarks

On Windows 11, open **Benchmarks** in the experimental GUI to run the suite or load a saved AI-Z HTML report. On Windows and Linux, `ai-z benchmark` writes the results table to stdout and progress to stderr. The keyboard instructions below apply to the Linux dashboard.

Press **F3** or **B** on a dashboard to compare measurements by device and backend. Each row represents a workload. Each GPU column uses a compute API such as Intel oneAPI (Level Zero), CUDA, [ROCm (HIP)](amd-linux.md#rocm-benchmarks), Vulkan or OpenCL.

The column headings and HTML results show the Level Zero API version, the ROCm release that supplied HIP and the Vulkan and OpenCL API versions advertised by each GPU. The **Hardware** page lists the system Vulkan loader and OpenCL platform versions, which can differ from the GPU values. On narrow screens, select a test to see its version in the status line. If AI-Z cannot verify a version, it shows just the backend name.

## Choose a category

The page opens on **Basic tests**. Use **↑/↓** in the left pane to choose a category. In the terminal, **Tab** switches between the category list and its results. **→** or **Enter** also moves from the list into the table. Narrow terminals show one pane at a time. On Windows, choose a category and select **Run benchmarks**.

| Category | Workloads |
| --- | --- |
| Basic tests | The original arithmetic, GEMM, VRAM, host-transfer and CPU tests. |
| Inference shapes | FP32 decode (1 token row) and prefill (128 rows) with 1024 × 2048 or 4096 × 4096 weights on OpenCL GPUs and ONNX Runtime CPUs. OpenCL also tests weight streaming and three dependent layers. |
| Memory scaling | OpenCL GPU uploads and downloads at 4 KiB, 1 MiB and 64 MiB. Single-threaded CPU copies at 32 KiB, 1 MiB and 32 MiB per buffer count bytes read and written. |

## Compare resident and streamed weights

Run `ai-z benchmark --category inference`. Each pair below does the same work on the GPU. Divide the resident GFLOPS by the streamed GFLOPS to find how many times as long the streamed pass took.

| Resident row | Streamed row | Work per pass | GPU weight buffer, resident → streamed |
| --- | --- | --- | --- |
| Decode 64 MiB | Decode streamed | One row × a 4096 × 4096 matrix | 64 MiB → 8 MiB |
| Prefill 64 MiB | Prefill streamed | 128 rows × the same matrix | 64 MiB → 8 MiB |
| 3 layers resident | 3 layers streamed | One row through three distinct 4096 × 4096 matrices | 192 MiB → 64 MiB |

Both large projections process eight tiles of 512 output columns. Prefill reuses each tile across 128 rows. In the layer test, each output vector becomes the next input on the GPU. Streaming uploads one tile or layer at a time from host RAM into a single reusable buffer. This fixed limit simulates too little VRAM without filling the GPU. Streaming requires separate GPU memory.

After one warmup, AI-Z takes the median of five passes timed on the host from submission through GPU completion. This includes the serialized uploads for streamed rows. Weight preparation, initial resident uploads, readback and verification are outside timing. AI-Z checks both edges of every tile on sampled rows and every element of each layer output.

Press **D** for microseconds per projection or three-layer pass. The weight rate counts each weight once per pass, including for prefill. The smaller 1024 × 2048 GPU projections use device timestamps with resident inputs. CPU timing covers ONNX Runtime calls. For actual model tokens per second, use the [inference panel](monitoring.md#monitor-llm-inference).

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
