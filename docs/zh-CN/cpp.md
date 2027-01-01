# C++ SDK

C++20 应用可使用 AI-Z 采集硬件指标或运行选定的基准测试。SDK 支持 Linux 和 Windows，构建时需要 nlohmann-json 开发头文件。当前用户的进程采样和 DRM 枚举使用 Linux 内核接口。可用的 GPU 计数器取决于设备和驱动。

## 安装与链接 {#install-and-link}

在 Linux 上，从 AI-Z 源码目录构建 SDK 并运行独立的示例程序。

```sh
cmake -S . -B build/sdk -DCMAKE_BUILD_TYPE=Release -DAI_Z_BUILD_CLI=OFF -DAI_Z_BUILD_WIN_GUI=OFF -DBUILD_TESTING=OFF
cmake --build build/sdk --config Release --parallel 4
cmake --install build/sdk --config Release --component SDK --prefix "$PWD/build/prefix"
cmake -S examples/cpp -B build/sample -DCMAKE_PREFIX_PATH="$PWD/build/prefix"
cmake --build build/sample --config Release
./build/sample/sample
```

Windows 用户请按[安装指南](installation.md)配置 x64 工具链和 vcpkg。安装 Release SDK，应用应使用兼容的 C++ 运行库。构建 CLI 后也可以单独安装 SDK 组件。

```cmake
find_package(aiz CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE aiz::sdk)
```

包含 `<aiz/aiz.h>`。Linux 上可参考 `examples/cpp/CMakeLists.txt`，将导入目标 `aiz::ai-z-probe` 对应的可执行文件复制到应用旁边，也可将 `AI_Z_PROBE_PATH` 设为该程序的绝对路径。

## 采集工作负载指标 {#sample-a-workload}

```cpp
aiz::GpuSampler gpus;
aiz::Metrics metrics(gpus);
metrics.prime();
std::this_thread::sleep_for(std::chrono::seconds{1});
std::cout << aiz::toJson(metrics.sample()) << '\n';
```

GPU 采样器的生命周期应覆盖整个 metrics 对象。在 Windows 上请在同一线程创建、轮询和销毁 GPU 会话。CPU 和 I/O 速率按线程保存基线。缺失的读数为 `std::nullopt`，磁盘和网络速率单位为 MiB/s。构造 `aiz::DmonStream(std::chrono::seconds{1}, 2)`，反复调用 `next()`，直到返回空的 optional。即使没有 GPU，一轮有效采样也会返回空向量。

## API 对照 {#api-correspondence}

| Python | C++ |
| --- | --- |
| `sample_cpu`, `sample_cpu_max_core`, `sample_cpu_cores`, `sample_cpu_temperatures` | `sampleCpu`, `sampleCpuMaxCore`, `sampleCpuCores`, `sampleCpuTemperatures` |
| `sample_ram`, `sample_disk_read`, `sample_disk_write`, `sample_network_rx`, `sample_network_tx` | `readRamUsage`, `sampleDiskRead`, `sampleDiskWrite`, `sampleNetworkRx`, `sampleNetworkTx` |
| `gpu_count`, `enumerate_gpus`, `sample_gpu`, `sample_all_gpus` | `gpuCount`, `enumerateLinuxGpus`, `sampleGpuTelemetry`, `sampleAllGpuTelemetry` |
| `nvml_gpu_count`, `nvml_read_gpu_name`, `nvml_read_telemetry`, `rocm_gpu_count` | `nvmlGpuCount`, `readNvmlGpuNameForGpu`, `readNvmlTelemetryForGpu`, `rocmSmiGpuCount` |
| `probe_hardware`, `HardwareInfo.probe`, `HardwareInfo.to_lines` | `HardwareInfo::probe`, `HardwareInfo::probe`, `HardwareInfo::toLines` |
| `Metrics`, `MetricsSample`, `GpuSampler`, `dmon` | `Metrics`, `MetricsSample`, `GpuSampler`, `DmonStream::next` |
| `ProcessSampler`, `ProcessInfo`, `ProcessGpuUsage`, `InferenceSampler`, `InferenceTelemetry` | `UserProcessSampler`, `UserProcess`, `ProcessGpuUsage`, `InferenceSampler`, `InferenceTelemetry` |
| `snapshot`, `to_dict` | `metricsSnapshotJson`, `toJson` |
| `list_benchmarks`, `benchmark`, `BenchmarkInfo`, `BenchmarkResult` | `listBenchmarks`, `benchmark`, `BenchmarkInfo`, `BenchmarkResult` |
| `__version__` | `AIZ_VERSION` |

除了版本宏，C++ 列中的名称均属于 `aiz`。两种 API 均提供 `Sample`、`RamUsage`、`GpuVendor`、`GpuTelemetry`、`LinuxGpuDevice`、`LinuxGpuTelemetry`、`NvmlTelemetry` 和 `HardwareInfo`。JSON 键和单位见 [Python API 参考](python-api.md)，其与原生成员和派生读数的对应关系见[共享字段定义](https://github.com/ai-z/ai-z/blob/main/src/aiz/sdk/record_fields.h)。进程记录的 `cpu` 包含进程标识、CPU 和内存字段，`gpus` 包含设备读数。

向 `InferenceSampler::sample(metrics, slots, timestamp)` 传入同一服务器的响应正文。实时采集可省略时间戳，回放时间戳必须递增。无效的输入组合会抛出 `std::invalid_argument`。`toJson(record)` 转换现有记录，`metricsSnapshotJson()` 在当前线程重新采样。

## 运行基准测试 {#run-a-benchmark}

设置 `BenchmarkFilter::device`、`gpu`、`backend` 或 `metrics` 来筛选项目。`listBenchmarks(filter)` 检查可用性。`benchmark(filter, progress, reportPath)` 运行选定项目。回调会在每次检查前收到从 1 开始的序号、项目总数、设备、指标和后端。抛出异常可取消执行。不可用的项目和失败的测量均带有错误信息。可选的 HTML 报告路径必须指向新文件。

用 `BenchmarkFilter::category` 选择一个[测试类别](benchmarks.md#choose-a-category)。默认为 `basic`，还可选择 `inference`、`memory`、`projections`、`streaming`、`attention` 和 `blocks`。查询和执行结果都包含规范化的 `category` 和 `metric` 键。属于其他类别的指标不会匹配。

```cpp
aiz::BenchmarkFilter filter;
filter.category = "projections";
filter.gpu = 0;
filter.metrics = {{"ffn_up_q4_k"}};
for (const auto& row : aiz::benchmark(filter)) {
    if (row.success) std::cout << row.backend << " " << row.summary << '\n';
    else std::cerr << row.error.value_or("Unavailable") << '\n';
}
```

矩阵投影的 `value` 是单行 GFLOPS，`summary` 列出所有行数的结果。测试上传块大小时，`value` 是实测最快配置的速率，`summary` 列出所有块大小的结果。

监测推理应用时，按 PCI 地址匹配 GPU，围绕应用自己的工作负载测量延迟。在设备空闲时运行硬件基准测试。若要使用应用自己的 ONNX 运行库执行 CPU MatMul 测试，请在首次探测前将 `AI_Z_ONNXRUNTIME_PATH` 设为该库的绝对路径。

## 推理示例 {#inference-examples}

使用已安装的 SDK 构建 `examples/cpp` 中的可选示例。使用支持 CUDA 的 LibTorch 和 CUDA 工具包，启用 `WITH_LIBTORCH` 后运行 `torch-monitor`，比较开启和关闭遥测时同步矩阵乘法的延迟。采样间隔为 250 ms，示例按 PCI 地址匹配首个可见的 CUDA 设备。若使用 ONNX Runtime，请启用 `WITH_ONNXRUNTIME` 并将 `ORT_INCLUDE_DIR` 和 `ORT_LIBRARY` 指向运行库的头文件目录和库文件。使用两个 2×2 浮点矩阵输入（`A`、`B`）和输出 `Y` 的 MatMul 模型运行 `ort-session matmul.onnx`。添加 `--cuda` 可验证禁用 CPU 回退的 CUDA 会话。
