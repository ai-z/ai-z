# Run benchmarks

Press **F3** or **B** on a dashboard to compare measurements by device and backend. Each row represents a workload. Each GPU column uses a compute API such as CUDA, [ROCm (HIP)](amd-linux.md#rocm-benchmarks), Vulkan or OpenCL.

The column headings and HTML results show the ROCm release that supplied HIP and the Vulkan and OpenCL API versions advertised by each GPU. The **Hardware** page lists the system Vulkan loader and OpenCL platform versions, which can differ from the GPU values. On narrow screens, select a test to see its version in the status line. If AI-Z cannot verify a version, it shows just the backend name.

## Run a single test

1. Pick a GPU and use **↑** or **↓** to select **VRAM Copy**. Use **←** or **→** to choose an available backend.
2. Press **Enter** to run the selected cell. Read the result in GB/s. Press **D** and check the detail line for the buffer size.
3. Move across the same row and run the next backend. Keep the device, workload and power settings the same for a useful comparison.

[![VRAM Copy on a GeForce RTX 4060 Ti with completed results for CUDA, Vulkan and OpenCL](../screenshots/benchmarks.png)](../screenshots/benchmarks.png)

Here, the three VRAM Copy results are from one run on one RTX 4060 Ti. The dots in the other rows mean those tests have yet to run.

For GPU arithmetic and VRAM tests, **D** also shows the batch size and timing spread. For example, `median of 5 x 12` means the result uses the middle time from five batches of twelve dispatches each. A large spread means the batches took different amounts of time. Check device load and clocks before comparing scores.

Press **Space** to expand or collapse a device. **D** reveals unavailable tests. A backend can be missing because of build options, the installed runtime, missing hardware features or an ambiguous device match.

## Choose the right test

| Question | Test | Unit |
| --- | --- | --- |
| How fast can the host feed the GPU and read data back? | PCIe RX and TX | GB/s per direction |
| How quickly can a kernel move device memory? | VRAM Read, Write and Copy | GB/s |
| How fast is floating-point arithmetic at each precision? | FP16, FP32 and FP64 | TFLOPS for FP16 and FP32, GFLOPS for FP64 |
| How fast are packed integer dot products? | INT4 and INT8 | TOPS |
| How fast can one CPU thread copy memory? | CPU memory bandwidth | GB/s |
| How quickly can ONNX Runtime multiply two CPU matrices? | ONNX FP32 MatMul | GFLOPS |

**An asterisk (\*) marks emulation.** For example, a backend may unpack INT4 values and operate on wider integers. Compare results with the same emulation status. [Under the hood](methodology.md) explains the timing, operation counts and verification.

## Run the suite

Press **1** to run all available tests, including those under collapsed devices. **Esc** stops the queue after the current test finishes. Benchmarks place load on the machine and can compete with training or inference. Pause other workloads when measuring a baseline.

Record the AI-Z build, driver, GPU, backend and power settings. Repeat the test after the device warms up. If results vary, check the temperature, clock and power readings in [Timelines](monitoring.md#read-a-timeline).

## Export an HTML report

Press **2** to export the results already collected. This leaves unrun cells untouched. To run a fresh suite from a shell and write a report, use

```sh
ai-z --bench-report
```

Open the HTML file at the printed path. The command-line report uses `n/a` for unavailable tests and `FAIL` with a reason for tests that ran unsuccessfully. Check the hardware information in the report before sharing it.
