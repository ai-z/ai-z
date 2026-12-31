# Under the hood

AI-Z times small workloads that isolate arithmetic, device memory and host transfers. A result tells you how fast a particular kernel or copy ran. To measure generation speed for a model, use the [inference panel](monitoring.md#monitor-llm-inference).

## Device matching

AI-Z matches devices exposed by Level Zero, CUDA, HIP, OpenCL and Vulkan to the monitoring inventory. It matches PCI addresses or Windows adapter identifiers (LUIDs). It accepts a missing identifier only when the system and runtime each expose a single compatible device. If it cannot identify a device unambiguously, it leaves the backend unavailable. Two drivers can assign different indices to the same board.

The build and runtime both matter. The oneAPI column uses the Intel Level Zero GPU driver with API 1.2 or later. CUDA uses the NVIDIA driver. The [ROCm column](amd-linux.md#rocm-benchmarks) on Linux loads HIP at runtime. OpenCL and Vulkan need their respective loaders, drivers and device features. For instance, the Vulkan compute path needs a queue with usable GPU timestamps.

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

Before the last timed batch of each GPU arithmetic, VRAM or GEMM test, AI-Z overwrites the first output word. The final batch must replace it to pass verification. Every FP16 arithmetic backend also runs an untimed dispatch with a multiplier of `1 + 2⁻¹⁰`. Its first checksum must match binary16 rounding to nearest-even or toward zero.

## GPU matrix multiplication

Each GEMM dispatch computes `C = A × B` for two **2048 × 2048** matrices already on the device. FP16 and BF16 inputs use FP32 accumulation and output. Signed INT8 inputs use INT32 accumulation and output. Each dispatch counts `2 × 2048³` operations. Input generation, packing, transfers and result checks are outside the timed batches.

Level Zero uses SIMD8 or SIMD16 subgroup matrix instructions. CUDA calls `cublasGemmEx` and ROCm calls `rocblas_gemm_ex`. For CUDA INT8, AI-Z stores A transposed before upload and requests the cuBLAS TN layout. The logical product stays the same. The result records the layout and the cuBLAS version when available.

All backends use device timestamps spanning the queued batch, including gaps between dispatches. AI-Z compares 144 output positions, including tile boundaries, with CPU dot products. One floating-point output must equal `64 × 64 + 1 = 4097`. An accumulator rounded to binary16 cannot represent that value.

## VRAM bandwidth

Adjacent work items access adjacent 16-byte vectors. The target buffer is **256 MiB**, reduced to fit API limits down to **128 MiB**. Copy needs two full buffers. These tests use the same warmup and median timing procedure as the arithmetic kernels.

| Test | What happens on the device | Bytes counted per dispatch |
| --- | --- | --- |
| Read | Read the input and accumulate checksums | One input buffer |
| Write | Write an index-dependent pattern | One output buffer |
| Copy | Read one buffer and write another | Two buffers |

AI-Z divides counted bytes by elapsed seconds and then by one billion for decimal GB/s. Ten copies of a 256 MiB buffer count **5,368,709,120 bytes** of traffic. At 10 ms total, that gives **536.87 GB/s**. Host transfers and checksum stores are excluded from the byte count.

After timing, AI-Z verifies sample values or checksums at the beginning, middle and end. The result is effective bandwidth. Caches, access patterns and competing workloads affect it. Integrated GPUs may use shared system RAM.

<a id="pcie-transfers"></a>

## Host transfers

The host-transfer test measures each direction separately using elapsed host time from batch submission through completion. CUDA and Level Zero use 256 MiB of pinned host memory, Vulkan uses host-visible coherent memory, and OpenCL uses pageable memory. These backends warm up twice and time ten 256 MiB copies per direction. ROCm warms up once and times sixteen 32 MiB pinned transfers. Each result records the size, copy count, memory type and timer.

After upload warmup, AI-Z writes a distinct marker to every page. It clears the host buffer after download warmup and checks every returned byte after timing. The host-transfer rows skip GPUs the backend identifies as integrated or sharing host memory.

The measured path depends on how the host and GPU are connected. For a PCIe device, compare each direction with its [link capacity](custom-views/index.md#pcie-readings). The test also works on separate-memory devices with another interconnect.

## CPU tests

**Memory bandwidth** uses one thread. After warmup it calls `memcpy` ten times on 128 MiB, counts both reads and writes, and compares the final buffers. It runs independently of ONNX Runtime.

**ONNX FP32 MatMul** multiplies two nonuniform 512 × 512 matrices using the default ONNX Runtime CPU thread settings. After warmup, AI-Z changes a checked input and measures five batches of four calls. It reports the median and spread. After each batch it verifies the final tensor’s type, dimensions and 25 reference dot products. Each call counts `2 × 512³` operations.

## Source code

The [GPU workload definitions](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_compute.h), [matrix test plan](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_matrix.h), [VRAM test plan](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_memory.h) and [CPU benchmarks](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/onnxruntime_bench.cpp) contain the constants, calculations and acceptance checks. Keep the AI-Z version with each report because these methods can change.
