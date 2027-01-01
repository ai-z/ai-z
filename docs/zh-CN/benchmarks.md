# 运行基准测试

在 Windows 11 的实验性图形界面中，打开「基准测试」可运行测试套件或加载已保存的 AI-Z HTML 报告。在 Windows 和 Linux 上，`ai-z benchmark` 将结果表写入标准输出，将进度写入标准错误。以下快捷键适用于 Linux 终端仪表盘。

在仪表盘按 **F3** 或 **B**，按设备和后端比较结果。每行代表一种负载，每个 GPU 列使用一种计算 API，如 Intel oneAPI (Level Zero)、CUDA、[ROCm (HIP)](amd-linux.md#rocm-benchmarks)、Vulkan 或 OpenCL。

列标题和 HTML 报告会显示 Level Zero API 版本、提供 HIP 的 ROCm 版本，以及各 GPU 声明的 Vulkan 和 OpenCL API 版本。**Hardware** 页显示系统 Vulkan 加载器和 OpenCL 平台版本，可能与 GPU 的版本不同。窄屏上选中测试可在状态栏查看版本。无法确认版本时只显示后端名。

## 选择测试类别 {#choose-a-category}

打开页面后默认选中**基础测试**。在左栏用 **↑/↓** 选择类别。在终端按 **Tab** 可在类别列表和结果之间切换，按 **→** 或 **Enter** 也可从列表进入结果表。较窄的终端一次显示一栏。在 Windows 中选择类别后，点击**运行基准测试**。

| 类别 | 测试内容 |
| --- | --- |
| 基础测试 | 原有的算术、GEMM、显存、主机传输和 CPU 测试。 |
| 推理矩阵形状 | 通过 ROCm、oneAPI 和 OpenCL 在 GPU 上模拟解码、预填充、分层计算、量化矩阵向量乘法和 KV 缓存注意力。安装 ONNX Runtime 后还可运行四项 CPU 投影测试。 |
| 内存规模测试 | OpenCL GPU 以 4 KiB、1 MiB、64 MiB 三种大小分别上传和下载。CPU 单线程复制测试每个缓冲区为 32 KiB、1 MiB 或 32 MiB，带宽计入读写双方的字节数。 |

## 对比权重常驻与分批传输 {#compare-resident-and-streamed-weights}

运行 `ai-z benchmark --category inference` 即可测试，无需加载模型。在仪表盘按 **D** 可查看每次投影、三层计算或查询的微秒数。要查看模型实际每秒生成的词元数，请使用[推理面板](monitoring.md#monitor-llm-inference)。

**Decode**（解码）将一行词元与权重矩阵相乘。**Prefill**（预填充）的 128 行共用同一组权重。**100% kept** 到 **0% kept** 中的百分比表示每轮结束后仍驻留在 GPU 上的权重比例。4096 × 4096 的 FP32 矩阵分成 8 块，每块对应 512 个输出列，全部在 GPU 上计算。限制缓冲区大小即可模拟显存不足，无需占满显存。

| 常驻比例 | 常驻权重 | 每轮上传量 | GPU 权重缓冲区 |
| --- | --- | --- | --- |
| 100% | 64 MiB | 0 | 64 MiB |
| 75% | 48 MiB | 16 MiB | 56 MiB |
| 50% | 32 MiB | 32 MiB | 40 MiB |
| 25% | 16 MiB | 48 MiB | 24 MiB |
| 0% | 0 | 64 MiB | 8 MiB |
| Overlap | 0 | 64 MiB | 16 MiB |

对比 **0% kept** 与 **overlap**。前者从主机内存上传一块权重，计算完再复用缓冲区。后者交替使用两个 8 MiB 的缓冲区，通过独立队列和事件让下一块的上传与当前计算有机会同时进行。能否提速取决于驱动和硬件。权重分批传输测试需要独立显存。

### 比较 GPU 后端 {#compare-gpu-backends}

在 Linux 上，**ROCm** 列使用 HIP 内核执行解码、量化 GEMV 和注意力计算，使用 rocBLAS 执行预填充。**oneAPI** 列通过 Intel Level Zero 使用 SIMD16 归约，FP32 预填充每块处理 8 行。两种后端都使用页锁定主机内存传输权重。为让传输与计算并行，HIP 使用独立的流，Level Zero 在支持时使用专用复制引擎。作为跨平台基准的 **OpenCL** 列使用可分页主机内存。要了解传输开销，请在同一列比较不同常驻比例的结果。

三项 **FP16 prefill** 测试使用 AMD rocBLAS 或 Intel XMX，以 FP16 输入、FP32 累加。每轮将 128 行输入乘以 4096 × 4096 的权重矩阵（32 MiB）。**100%** 将权重全部常驻显存，**0%** 使用一个缓冲区依次传输 8 个 4 MiB 的分块，**dbl** 则交替使用两个缓冲区。由于计算精度和传输量都发生变化，请与 FP32 测试分开比较。

### 分层计算 {#layer-placement}

每项测试将一个向量依次乘以三个不同的 4096 × 4096 FP32 矩阵。**3 layers resident** 将 192 MiB 权重常驻 GPU。**3 layers streamed** 每次将一层权重上传到 64 MiB 的缓冲区。**1 CPU + 2 GPU** 和 **2 CPU + 1 GPU** 在一个 CPU 线程上计算前一层或前两层，将得到的 16 KiB 向量上传一次，再用常驻 GPU 的权重完成其余计算。耗时包含 CPU 计算和交接。可对比相同三层计算的 GFLOPS，或用两次耗时相除得到减速倍数。

### 量化权重和 KV 缓存注意力 {#quantized-weights-and-kv-attention}

- **INT4 GEMV** 和 **INT8 GEMV** 将含 4096 个元素的 FP16 向量与常驻 GPU 的 4096 × 4096 矩阵相乘。GPU 解包有符号权重，每 32 个权重使用一个 FP32 缩放因子，以 FP32 累加。GFLOPS 按每个权重两次运算计算。解包和缩放计入耗时，但不计入运算量。
- **KV attention** 对一个维度为 64 的注意力头执行一次查询，分别使用 4K、16K、32K 和 128K 个词元（1K = 1024）。耗时包含缩放点积、softmax 和对值向量的加权求和。计算有效 GB/s 时，每次查询将常驻显存的 FP32 键和值各计一次，分别为 2、8、16 和 64 MiB。

以上 GPU 测试预热一次后，在主机端计时至 GPU 完成，取 5 轮的中位数。准备工作、常驻权重的首次上传、回读和验证均不计时。AI-Z 对照 CPU 计算结果检查抽样行中每块的首尾两列、各层和 GEMV 的全部输出以及注意力输出的每个维度。较小的 1024 × 2048 GPU 投影使用设备时间戳，输入已在显存中。两种矩阵规模的纯 CPU 投影均测量 ONNX Runtime 调用耗时。

## 运行单项测试 {#run-a-single-test}

1. 选择**基础测试**并按 **Tab**，再选择 GPU，用 **↑** 或 **↓** 选中 **VRAM Copy**。按 **←** 或 **→** 选择可用后端。
2. 按 **Enter** 运行选中的单元格，查看以 GB/s 表示的结果。按 **D** 在详情行查看缓冲区大小。
3. 在同一行移动到下一个后端并运行。比较时请保持设备、负载和电源设置一致。

[![GeForce RTX 4060 Ti 上 VRAM Copy 的 CUDA、Vulkan 和 OpenCL 测试结果](../../screenshots/benchmarks.png)](../../screenshots/benchmarks.png)

图中三个 VRAM Copy 结果来自同一块 RTX 4060 Ti 的同一次测试。其他行的点表示尚未运行。

GPU 算术、矩阵和显存测试中，**D** 还显示批大小和耗时离散程度。例如，`median of 5 x 12` 表示每批调度 12 次，共测 5 批，取耗时中位数。离散程度大表示各批耗时差异大，比较前请检查设备负载和频率。

按 **Space** 展开或折叠设备。**D** 显示不可用的测试。后端缺失可能源于构建选项、运行库、硬件功能缺失或无法唯一匹配设备。

## 选择合适的测试 {#choose-the-right-test}

| 问题 | 测试 | 单位 |
| --- | --- | --- |
| 主机与 GPU 之间读写数据有多快？ | Host to GPU 和 GPU to host | 每个方向 GB/s |
| 内核搬移设备内存数据有多快？ | VRAM Read、Write 和 Copy | GB/s |
| 不同精度的浮点运算有多快？ | FP16、FP32 和 FP64 | FP16、FP32 用 TFLOPS，FP64 用 GFLOPS |
| 打包整数点积有多快？ | INT4 和 INT8 | TOPS |
| GPU 稠密矩阵乘法有多快？ | FP16 GEMM、BF16 GEMM 和 INT8 GEMM | 浮点用 TFLOPS，INT8 用 TOPS |
| 单个 CPU 线程复制内存有多快？ | CPU 内存带宽 | GB/s |
| ONNX Runtime 在 CPU 上做矩阵乘法有多快？ | ONNX FP32 MatMul | GFLOPS |

**星号（\*）表示模拟执行。** 例如，后端可能解包 INT4，用更宽的整数运算。请对比模拟状态相同的结果。计时、运算计数和验证方式见[测试原理](methodology.md)。

## Intel GPU 和矩阵测试 {#intel-gpus-and-matrix-tests}

在支持的 Intel GPU 上，**oneAPI** 通过 Level Zero 驱动运行。OpenCL 和 Vulkan 仍可单独选择。按 **D** 查看单元格不可用的原因。例如，共享主机内存的 GPU 会跳过主机传输测试。

选择 **GEMM** 行测量稠密矩阵乘法。驱动声明支持时，Intel 使用子组矩阵指令（DPAS）。NVIDIA 使用 cuBLAS，Linux 上的 AMD 使用 rocBLAS。只有对应的矩阵测试需要这些可选 BLAS 库。其他 FP16 和 INT8 行测量向量算术和打包点积，比较设备时请分开看。

## 运行整套测试 {#run-the-suite}

`ai-z benchmark` 在检测硬件和运行可用的基础测试时显示进度。运行进阶套件时使用 `ai-z benchmark --category inference` 或 `ai-z benchmark --category memory`。完成后打印与基准测试页相同的结果表，然后返回命令行。用 `ai-z benchmark > results.txt` 可只保存结果表，进度仍写入标准错误。如果某项测量失败，命令会在标准错误中列出设备、测试和原因，并以状态码 1 退出。不可用的测试会被跳过。

在基准测试页按 **1** 运行所选类别下的可用测试，包括已折叠的设备。按 **Esc** 在当前测试完成后停止队列。测试会与训练或推理争用资源，测基线时请暂停其他任务。

记录 AI-Z 构建版本、驱动、GPU、后端和电源设置。设备预热后重测。如有波动，在[时间线](monitoring.md#compare-live-bars-and-timelines)查看温度、频率和功耗。

## 导出 HTML 报告 {#export-an-html-report}

按 **2** 导出所选类别的已有结果，尚未运行的单元格保持原状。要从命令行重新运行基础测试并生成报告，执行以下命令。

```sh
ai-z --bench-report
```

打开输出路径中的 HTML 文件。命令行报告用 `n/a` 标记不可用的测试，用 `FAIL` 和原因标记失败的测试。分享前请检查报告中的硬件信息。
