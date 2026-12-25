# 测试原理

AI-Z 用小型负载分别测量算术运算、设备内存访问和主机传输。结果反映特定内核或复制操作的速度。要测量模型生成速度，请用[推理面板](monitoring.md#monitor-llm-inference)。

## 设备匹配 {#device-matching}

AI-Z 通过 PCI 地址或 Windows 适配器标识符（LUID），将 Level Zero、CUDA、HIP、OpenCL 和 Vulkan 设备与监控列表匹配。仅当系统和运行时各自只有一个兼容设备时，才允许缺少标识符。不能唯一确定设备时，该后端不可用。不同驱动可能给同一块卡分配不同的序号。

构建和运行环境都会影响可用性。oneAPI 列使用支持 API 1.2 或更高版本的 Intel Level Zero GPU 驱动。CUDA 使用 NVIDIA 驱动。Linux 的 [ROCm 列](amd-linux.md#rocm-benchmarks)在运行时加载 HIP。OpenCL 和 Vulkan 需要各自的加载器、驱动和设备功能。例如 Vulkan 计算需要支持 GPU 时间戳的队列。

## GPU 算术运算 {#gpu-arithmetic}

每次调度启动 **262,144 个工作项**，每项迭代 **256 次**。预热从两次调度开始，每批翻倍，直到 GPU 累计工作至少 100 ms 或累计预热 2,046 次调度。内核编译、缓冲区准备、预热和验证均不计时。

根据最后一批预热时间固定每批调度次数（10 到 256），目标是每批 GPU 工作 5 ms。测量五批，剔除无效计时，用单批工作量除以批耗时中位数。详情和 HTML 报告显示批大小和耗时离散度，计算式为 `100 × (longest − shortest) / median`。离散度小只反映本次运行，多次运行间频率和竞争负载可能变化。

| 测试 | 每个工作项每次迭代的工作 | 计入的运算次数 |
| --- | --- | --- |
| FP16, FP32, FP64 | 四条独立的融合乘加 | 8 |
| INT8 | 四对有符号 8 位数做点积，累加到整数 | 8 |
| INT4 | 八对有符号 4 位数做点积，累加到整数 | 16 |

乘法和加法分别计数。打包、索引和校验和计算耗时但不计入运算次数。报告以每秒十亿次浮点或整数运算（GFLOPS 或 GOPS）表示。表格将 FP16、FP32、INT8 和 INT4 结果除以 1,000，换算为 TFLOPS 或 TOPS。

一批调度十次的 FP32 运算次数为 `262144 × 256 × 10 × 8 = 5,368,709,120`。若共耗时 2 ms，结果约为 **2,684 GFLOPS**，表中显示 **2.68 TFLOPS**。

### 为什么有些结果带星号 {#why-some-results-have-a-star}

后端可以用更宽的指令实现某种格式，例如解包 INT4 有符号半字节，或在 FP16 每步舍入到半精度。AI-Z 用 **\*** 标记此类路径。额外指令会影响耗时。

即使 GPU 原生支持 INT4 矩阵运算，INT4 着色器结果仍可能带星号。该测试使用打包点积，而厂商的 Tensor Core 峰值通常针对矩阵运算。比较设备时请保持负载和代码路径一致。

### 结果验证 {#verification}

AI-Z 从最后一次算术调度取首尾输出和中间两个等距输出，与 CPU 计算结果比较。整数必须完全一致，浮点数允许少量舍入误差。FP64 内核报告舍入到 FP32 时丢失的残差，可检测误用单精度的情况。

Level Zero、OpenCL 和 Vulkan 的 FP16 另做一次不计时的调度，乘数为 `1 + 2⁻¹⁰`。首个校验和须符合 binary16 的最近偶数舍入或向零舍入，以检测能通过常规整数值检查的 FP32 误用。

## GPU 矩阵乘法 {#gpu-matrix-multiplication}

每次 GEMM 调度对设备上的两个 **2048 × 2048** 矩阵计算 `C = A × B`。FP16 和 BF16 输入用 FP32 累加和输出，有符号 INT8 用 INT32 累加和输出。每次计 `2 × 2048³` 次运算。生成输入、打包、传输和验证均不计时。

Level Zero 使用 SIMD8 或 SIMD16 的分块子组矩阵乘加内核。CUDA 调用 `cublasGemmEx`，ROCm 调用 `rocblas_gemm_ex`，均使用列主序输入。各路径使用相同的确定性非均匀有符号数据。AI-Z 用 CPU 点积检查包括分块边界在内的 144 个输出位置。输入为小整数，三种精度都能精确表示参考值。

预热和五批中位数算法与算术测试相同。Level Zero 汇总各 GPU 内核时间戳的差值，CUDA 和 ROCm 在每批前后记录事件。内核调优、矩阵大小和库的算法选择都会影响结果，实测值可能不同于矩阵吞吐峰值。

## 显存带宽 {#vram-bandwidth}

相邻工作项访问相邻的 16 字节向量。缓冲区目标大小为 **256 MiB**，按 API 限制最小可缩至 **128 MiB**。复制需要两个完整缓冲区。预热和中位数计时与算术测试相同。

| 测试 | 设备上的操作 | 每次调度计入的字节量 |
| --- | --- | --- |
| Read | 读取输入并累加校验和 | 一个输入缓冲区 |
| Write | 写入随索引变化的数据模式 | 一个输出缓冲区 |
| Copy | 从一个缓冲区读出并写入另一个 | 两个缓冲区 |

字节数除以耗时秒数，再除以十亿得到十进制 GB/s。复制 256 MiB 缓冲区十次共计 **5,368,709,120 字节**。若耗时 10 ms，结果为 **536.87 GB/s**。主机传输和写入校验和不计入字节数。

计时后检查开头、中间和末尾的样本值或校验和。结果为有效带宽，受缓存、访问模式及其他负载影响。集成 GPU 可能共享系统内存。

## PCIe 传输 {#pcie-transfers}

PCIe 测试分别测量主机内存到 GPU（**RX**）和反向（**TX**）的复制耗时。CUDA 和 Level Zero 使用 256 MiB 页锁定主机内存，每方向预热 2 次、计时 10 次。ROCm 使用 32 MiB 页锁定缓冲区，每方向预热 1 次、计时 16 次。Vulkan 和 OpenCL 使用 256 MiB 缓冲区，每方向预热 2 次、计时 10 次。CUDA 和 OpenCL 用设备事件计时，其余三者测量主机等待至完成的时间。Vulkan 依次优先选择专用传输队列、计算队列、图形队列。

上传预热后，AI-Z 在每页写入不同标记。下载预热后清空主机缓冲区，计时结束后核对返回的每个字节。后端认定为集成或共享主机内存的 GPU 不运行此测试。

测试自行产生流量，即使驱动没有实时 PCIe 计数器也可能运行。可与单方向[链路容量](custom-views/index.md#pcie-readings)比较。VRAM Copy 的缓冲区都在设备上，数值可能大得多。

## CPU 测试 {#cpu-tests}

**Memory bandwidth** 使用单线程。预热后对 128 MiB 数据调用 `memcpy` 十次，读写均计入，最后比较缓冲区。无需 ONNX Runtime。

**ONNX FP32 MatMul** 用 ONNX Runtime 在 CPU 上将两个 512 × 512 全 1 矩阵相乘。先检查预热的首个输出是否为 512，再计时 20 次调用，每次算 `2 × 512³` 次运算。

## 源码 {#source-code}

[GPU 负载定义](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_compute.h)、[矩阵测试方案](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_matrix.h)、[显存测试方案](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/gpu_memory.h)和 [CPU 基准测试](https://github.com/ai-z/ai-z/blob/master/src/aiz/bench/onnxruntime_bench.cpp)包含常量、计算方式和验收检查。方法可能变化，请在每份报告中保留 AI-Z 版本。
