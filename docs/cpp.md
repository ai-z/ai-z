# C++ SDK

Use AI-Z from a C++20 application to sample hardware or run a selected benchmark. The SDK builds on Linux and Windows. Building it requires the nlohmann-json development headers. Linux user-process sampling and DRM enumeration use Linux kernel interfaces. Available GPU counters depend on the adapter and driver.

## Install and link

From the AI-Z source directory on Linux, build the SDK and run the standalone consumer example.

```sh
cmake -S . -B build/sdk -DCMAKE_BUILD_TYPE=Release -DAI_Z_BUILD_CLI=OFF -DAI_Z_BUILD_WIN_GUI=OFF -DBUILD_TESTING=OFF
cmake --build build/sdk --config Release --parallel 4
cmake --install build/sdk --config Release --component SDK --prefix "$PWD/build/prefix"
cmake -S examples/cpp -B build/sample -DCMAKE_PREFIX_PATH="$PWD/build/prefix"
cmake --build build/sample --config Release
./build/sample/sample
```

On Windows use the x64 toolchain and vcpkg settings from the [installation guide](installation.md). Install the Release SDK and use a matching C++ runtime in your application. The SDK component can also be installed from a CLI build.

```cmake
find_package(aiz CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE aiz::sdk)
```

Include `<aiz/aiz.h>`. On Linux copy the imported executable `aiz::ai-z-probe` beside your application as shown in `examples/cpp/CMakeLists.txt`, or set `AI_Z_PROBE_PATH` to the absolute path of the installed helper.

## Sample a workload

```cpp
aiz::GpuSampler gpus;
aiz::Metrics metrics(gpus);
metrics.prime();
std::this_thread::sleep_for(std::chrono::seconds{1});
std::cout << aiz::toJson(metrics.sample()) << '\n';
```

Keep the GPU sampler alive for the lifetime of the metrics object. On Windows create, poll and destroy a GPU session on the same thread. CPU and I/O rates use per-thread baselines. A missing rate is `std::nullopt`. Disk and network rates use MiB/s. For streaming, construct `aiz::DmonStream(std::chrono::seconds{1}, 2)` and call `next()` until the optional batch is empty. A present batch can contain zero GPUs.

## API correspondence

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

Names in the C++ column belong to `aiz`, except the version macro. Both APIs expose `Sample`, `RamUsage`, `GpuVendor`, `GpuTelemetry`, `LinuxGpuDevice`, `LinuxGpuTelemetry`, `NvmlTelemetry` and `HardwareInfo`. Use the [Python field and unit reference](python-api.md) for JSON keys. The [shared field definitions](https://github.com/ai-z/ai-z/blob/main/src/aiz/sdk/record_fields.h) map those keys to native members and derived readings. In a process row, `cpu` contains the identity, CPU and RAM fields, and `gpus` holds the device readings.

Pass response bodies from one server to `InferenceSampler::sample(metrics, slots, timestamp)`. Omit the timestamp for live input. Replay timestamps must increase. Invalid input combinations throw `std::invalid_argument`. `toJson(record)` converts an existing record. `metricsSnapshotJson()` takes a new sample on the current thread.

## Run a benchmark

Set `BenchmarkFilter::device`, `gpu`, `backend` or `metrics` to narrow the catalog. `listBenchmarks(filter)` checks availability. `benchmark(filter, progress, reportPath)` runs the selection. The callback receives the one-based index, total, device, metric and backend before each check. Throwing cancels the run. Unavailable entries and failed measurements carry an error. An optional HTML report path must be new.

Select one [benchmark category](benchmarks.md#choose-a-category) with `BenchmarkFilter::category`. The default is `basic`. Other choices are `inference`, `memory`, `projections`, `streaming`, `attention` and `blocks`. Both discovery and execution return the canonical `category` and `metric` keys. A metric outside the selected category gives no matches.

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

For a projection sweep, `value` gives single-row GFLOPS and `summary` includes every row count. Streaming sweeps use the fastest tested configuration for `value` and include all chunk sizes in `summary`.

When sampling an inference application, match GPU readings by PCI address and take latency measurements around the application's own workload. Run hardware benchmarks during an idle interval. For the ONNX CPU MatMul benchmark, set `AI_Z_ONNXRUNTIME_PATH` to the application runtime's absolute library path before the first runtime probe.

## Inference examples

Build the optional examples in `examples/cpp` against the installed SDK. Enable `WITH_LIBTORCH` with a CUDA-enabled LibTorch distribution and CUDA toolkit. Run `torch-monitor` to compare synchronized matrix-product latency with and without telemetry at 250 ms intervals. The example matches the first visible CUDA device by PCI address. Enable `WITH_ONNXRUNTIME` with `ORT_INCLUDE_DIR` and `ORT_LIBRARY` pointing to your runtime. Run `ort-session matmul.onnx` with a float MatMul model accepting two 2×2 inputs named `A` and `B` and an output named `Y`. Append `--cuda` to test a CUDA session with CPU fallback disabled.
