# Under the hood

AI-Z times small workloads that isolate arithmetic, device memory and host transfers. A result tells you how fast a particular kernel or copy ran. To measure generation speed for a model, use the [inference panel](monitoring.md#monitor-llm-inference).

## Device matching

AI-Z matches devices exposed by CUDA, HIP, OpenCL and Vulkan to the monitoring inventory. On multi-GPU systems it uses PCI addresses. If it cannot identify a device unambiguously, it leaves the backend unavailable. Two drivers can assign different indices to the same board.

The build and runtime both matter. CUDA uses the NVIDIA driver. The [ROCm column](amd-linux.md#rocm-benchmarks) on Linux loads HIP at runtime. OpenCL and Vulkan need their respective loaders, drivers and device features. For instance, the Vulkan compute path needs a queue with usable GPU timestamps.

## GPU arithmetic

A dispatch launches **262,144 work items**. Each runs **256 iterations**. AI-Z starts with two warmup dispatches and doubles the warmup batch until it accumulates at least 100 ms of GPU work or reaches 2,046 total warmup dispatches. Kernel compilation, buffer setup, warmup and verification fall outside the measured interval.

The final warmup time determines a fixed batch size of 10 to 256 dispatches, targeting 5 ms of GPU work per batch. AI-Z times five batches, rejects invalid timings and divides the work in one batch by the median batch time. Details and HTML reports show the batch size and timing spread, calculated as `100 × (longest − shortest) / median`. A small spread describes that run only. Clocks and competing work can change between runs.

| Test | Work per iteration per item | Operations counted |
| --- | --- | --- |
| FP16, FP32, FP64 | Four independent fused multiply-adds | 8 |
| INT8 | Dot product of four signed 8-bit pairs, accumulated into an integer | 8 |
| INT4 | Dot product of eight signed 4-bit pairs, accumulated into an integer | 16 |

Each multiply and add counts separately. Packing, indexing and checksum work consume time but add nothing to the operation count. The report gives billions of floating-point or integer operations per second (GFLOPS or GOPS). The table divides FP16, FP32, INT8 and INT4 results by 1,000 for TFLOPS or TOPS.

For a batch of ten dispatches, FP32 performs `262144 × 256 × 10 × 8 = 5,368,709,120` counted operations. If the ten timed dispatches take 2 ms in total, the result is about **2,684 GFLOPS**, or **2.68 TFLOPS** in the table.

### Why some results have a star

A backend can implement a format with wider instructions. It might unpack signed nibbles for INT4 or round each step to half precision for FP16. AI-Z marks this path with **\***. These extra instructions affect elapsed time.

A GPU with native INT4 matrix hardware can still show a starred INT4 shader result. The test uses packed dot products. Vendor peak Tensor Core ratings typically describe matrix operations, so use the same workload and code path when comparing devices.

### Verification

AI-Z checks the first and last outputs and two evenly spaced interior outputs from the last arithmetic dispatch against CPU calculations. Integer results must match exactly. Floating-point checks allow small rounding differences. For FP64 the kernel reports the residual lost when rounding to FP32, which helps catch a kernel accidentally running in single precision.

## VRAM bandwidth

Adjacent work items access adjacent 16-byte vectors. The target buffer is **256 MiB**, reduced to fit API limits down to **128 MiB**. Copy needs two full buffers. These tests use the same warmup and median timing procedure as the arithmetic kernels.

| Test | What happens on the device | Bytes counted per dispatch |
| --- | --- | --- |
| Read | Read the input and accumulate checksums | One input buffer |
| Write | Write an index-dependent pattern | One output buffer |
| Copy | Read one buffer and write another | Two buffers |

AI-Z divides counted bytes by elapsed seconds and then by one billion for decimal GB/s. Ten copies of a 256 MiB buffer count **5,368,709,120 bytes** of traffic. At 10 ms total, that gives **536.87 GB/s**. Host transfers and checksum stores are excluded from the byte count.

After timing, AI-Z verifies sample values or checksums at the beginning, middle and end. The result is effective bandwidth. Caches, access patterns and competing workloads affect it. Integrated GPUs may use shared system RAM.

## PCIe transfers

The PCIe test copies data from host memory to the GPU (**RX**) and back (**TX**), timing each direction separately. The CUDA path uses a 256 MiB pinned host allocation, two warmup transfers and ten timed transfers per direction. ROCm uses a 32 MiB pinned buffer with one warmup and sixteen timed transfers per direction. Vulkan and OpenCL each use a 256 MiB buffer, two warmups and ten timed transfers per direction. CUDA and OpenCL use device events. ROCm and Vulkan use elapsed host time through completion.

After upload warmup, AI-Z writes a distinct marker to every page. It clears the host buffer after download warmup and checks every returned byte after timing. The PCIe test is unavailable for GPUs the backend identifies as integrated or sharing host memory.

This test generates traffic and can work even if the driver has no live PCIe counters. Compare its result with [link capacity](custom-views/index.md#pcie-readings) per direction. VRAM Copy keeps the buffers on the device and can produce much larger numbers.

## CPU tests

**Memory bandwidth** uses one thread. After warmup it calls `memcpy` ten times on 128 MiB, counts both reads and writes, and compares the final buffers. It runs independently of ONNX Runtime.

**ONNX FP32 MatMul** multiplies two 512 × 512 matrices of ones using ONNX Runtime on the CPU. AI-Z checks the first output of a warmup run against 512, then times 20 calls. It counts `2 × 512³` operations per call.

## Source code

The [GPU workload definitions](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_compute.h), [VRAM test plan](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_memory.h) and [CPU benchmarks](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/onnxruntime_bench.cpp) contain the constants, calculations and acceptance checks. Keep the AI-Z version with each report because these methods can change.
