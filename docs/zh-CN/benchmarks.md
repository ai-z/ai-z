# 运行基准测试

在 Windows 11 的实验性图形界面中，打开「基准测试」可运行测试套件或加载已保存的 AI-Z HTML 报告。在 Windows 和 Linux 上，`ai-z benchmark` 将结果表写入标准输出，将进度写入标准错误。以下快捷键适用于 Linux 终端仪表盘。

在仪表盘按 **F3** 或 **B**，按设备和后端比较结果。每行代表一种负载，每个 GPU 列使用一种计算 API，如 Intel oneAPI (Level Zero)、CUDA、[ROCm (HIP)](amd-linux.md#rocm-benchmarks)、Vulkan 或 OpenCL。

列标题和 HTML 报告会显示 Level Zero API 版本、提供 HIP 的 ROCm 版本，以及各 GPU 声明的 Vulkan 和 OpenCL API 版本。**Hardware** 页显示系统 Vulkan 加载器和 OpenCL 平台版本，可能与 GPU 的版本不同。窄屏上选中测试可在状态栏查看版本。无法确认版本时只显示后端名。

## 选择测试类别 {#choose-a-category}

打开页面后默认选中**基础测试**。在左栏用 **↑/↓** 选择类别。在终端按 **Tab** 可在类别列表和结果之间切换，按 **→** 或 **Enter** 也可从列表进入结果表。较窄的终端一次显示一栏。在 Windows 中选择类别后，点击**运行基准测试**。

| 类别 | 测试内容 |
| --- | --- |
| 基础测试 | 原有的算术、GEMM、显存、主机传输和 CPU 测试。 |
| 推理矩阵形状 | 使用相同的 1024 × 2048 权重矩阵，测量 1 行词元（解码）和 128 行词元（预填充）的 FP32 投影。支持 OpenCL GPU 及安装了 ONNX Runtime 的 CPU。结果以 GFLOPS 表示，详情还显示每次投影耗时多少微秒。 |
| 内存规模测试 | OpenCL GPU 以 4 KiB、1 MiB、64 MiB 三种大小分别上传和下载。CPU 单线程复制测试每个缓冲区为 32 KiB、1 MiB 或 32 MiB，带宽计入读写双方的字节数。 |

投影测试的多次调用复用相同的权重。GPU 计时从输入已在显存中时开始，只测设备执行时间。CPU 计时包含 ONNX Runtime 调用。每次投影的耗时对应一次矩阵运算。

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
