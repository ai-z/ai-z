# 运行基准测试

在 Windows 11 的实验性图形界面中，打开「基准测试」可运行测试套件或加载已保存的 AI-Z HTML 报告。在 Windows 和 Linux 上，`ai-z benchmark` 将结果表写入标准输出，将进度写入标准错误。以下快捷键适用于 Linux 终端仪表盘。

在仪表盘按 **F3** 或 **B**，按设备和后端比较结果。每行代表一种负载，每个 GPU 列使用一种计算 API，如 Intel oneAPI (Level Zero)、CUDA、[ROCm (HIP)](amd-linux.md#rocm-benchmarks)、Vulkan 或 OpenCL。

列标题和 HTML 报告会显示 Level Zero API 版本、提供 HIP 的 ROCm 版本，以及各 GPU 声明的 Vulkan 和 OpenCL API 版本。**Hardware** 页显示系统 Vulkan 加载器和 OpenCL 平台版本，可能与 GPU 的版本不同。窄屏上选中测试可在状态栏查看版本。无法确认版本时只显示后端名。

## 选择测试类别 {#choose-a-category}

打开页面后默认选中**基础测试**。在左栏用 **↑/↓** 选择类别。在终端按 **Tab** 可在类别列表和结果之间切换，按 **→** 或 **Enter** 也可从列表进入结果表。较窄的终端一次显示一栏。在 Windows 中选择类别后，点击**运行基准测试**。

| 类别 | 测试内容 |
| --- | --- |
| 基础测试 | 原有的算术、GEMM、显存、主机传输和 CPU 测试。 |
| 推理矩阵形状 | 在 OpenCL GPU 和安装了 ONNX Runtime 的 CPU 上，使用 1024 × 2048 或 4096 × 4096 的权重矩阵测量 FP32 解码（1 行词元）和预填充（128 行词元）投影。OpenCL 还可测试权重分批传输和三层串行计算。 |
| 内存规模测试 | OpenCL GPU 以 4 KiB、1 MiB、64 MiB 三种大小分别上传和下载。CPU 单线程复制测试每个缓冲区为 32 KiB、1 MiB 或 32 MiB，带宽计入读写双方的字节数。 |

## 对比权重常驻与分批传输 {#compare-resident-and-streamed-weights}

运行 `ai-z benchmark --category inference`。下表中每对测试的 GPU 计算量相同。用权重常驻时的 GFLOPS 除以分批传输时的 GFLOPS，即可得出分批传输的耗时是常驻时的几倍。

| 权重常驻 | 分批传输 | 每轮计算 | GPU 权重缓冲区，常驻 → 分批传输 |
| --- | --- | --- | --- |
| Decode 64 MiB | Decode streamed | 1 行乘以 4096 × 4096 矩阵 | 64 MiB → 8 MiB |
| Prefill 64 MiB | Prefill streamed | 128 行乘以同一矩阵 | 64 MiB → 8 MiB |
| 3 layers resident | 3 layers streamed | 1 行依次乘以三个不同的 4096 × 4096 矩阵 | 192 MiB → 64 MiB |

两种大矩阵投影都分为 8 块，每块对应 512 个输出列。预填充时，128 行共用每块权重。在三层测试中，每层的输出向量留在 GPU 上，作为下一层的输入。分批传输时，每次从主机内存上传一块或一层权重，复用同一个缓冲区。固定缓冲区大小就能模拟显存不足，无需占满显存。分批传输测试需要独立显存。

预热一次后，AI-Z 在主机端测量从提交到 GPU 执行完毕的时间，取 5 轮的中位数。分批传输时，串行上传也计入耗时。权重准备、常驻权重的首次上传、结果回读和验证均不计时。AI-Z 会检查抽样行中每块的首尾两列，以及每层输出的所有元素。

按 **D** 查看每次投影或每轮三层计算的微秒数。计算权重吞吐量时，每轮的每个权重只计一次，预填充也一样。较小的 1024 × 2048 GPU 投影使用设备时间戳，计时前输入已在显存中。CPU 计时包含 ONNX Runtime 调用。要查看模型实际每秒生成的词元数，请使用[推理面板](monitoring.md#monitor-llm-inference)。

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
