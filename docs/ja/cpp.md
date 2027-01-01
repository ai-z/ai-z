# C++ SDK

C++20 アプリケーションから AI-Z を使ってハードウェアの状態を取得し、選択したベンチマークを実行できます。SDK は Linux と Windows に対応し、ビルドには nlohmann-json の開発用ヘッダーが必要です。現在のユーザーのプロセス計測と DRM デバイスの列挙には Linux のカーネルインターフェースを使います。取得可能な GPU カウンターは機種とドライバーによって異なります。

## インストールとリンク {#install-and-link}

Linux では AI-Z のソースディレクトリで SDK をビルドし、独立したサンプルアプリを実行します。

```sh
cmake -S . -B build/sdk -DCMAKE_BUILD_TYPE=Release -DAI_Z_BUILD_CLI=OFF -DAI_Z_BUILD_WIN_GUI=OFF -DBUILD_TESTING=OFF
cmake --build build/sdk --config Release --parallel 4
cmake --install build/sdk --config Release --component SDK --prefix "$PWD/build/prefix"
cmake -S examples/cpp -B build/sample -DCMAKE_PREFIX_PATH="$PWD/build/prefix"
cmake --build build/sample --config Release
./build/sample/sample
```

Windows では[インストールガイド](installation.md)に従って x64 ツールチェーンと vcpkg を設定します。Release SDK をインストールし、アプリ側でも互換性のある C++ ランタイムを使用してください。CLI のビルドから SDK コンポーネントだけをインストールすることもできます。

```cmake
find_package(aiz CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE aiz::sdk)
```

`<aiz/aiz.h>` をインクルードします。Linux では `examples/cpp/CMakeLists.txt` の例に従い、インポートターゲット `aiz::ai-z-probe` の実行ファイルをアプリと同じディレクトリに配置するか、`AI_Z_PROBE_PATH` にヘルパーの絶対パスを設定します。

## ワークロードの計測 {#sample-a-workload}

```cpp
aiz::GpuSampler gpus;
aiz::Metrics metrics(gpus);
metrics.prime();
std::this_thread::sleep_for(std::chrono::seconds{1});
std::cout << aiz::toJson(metrics.sample()) << '\n';
```

GPU サンプラーは metrics オブジェクトを使い終わるまで保持します。Windows では GPU セッションの生成、取得、破棄を同一スレッドで行います。CPU と I/O のレートはスレッドごとに前回値を保持します。欠測値は `std::nullopt` です。ディスクとネットワークの単位は MiB/s です。連続計測には `aiz::DmonStream(std::chrono::seconds{1}, 2)` を生成し、optional が空になるまで `next()` を呼びます。GPU がない場合でも、有効な回の結果は空のベクターになります。

## API 対応表 {#api-correspondence}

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

バージョンマクロを除き、C++ 列の名前は `aiz` 名前空間に属します。両 API で `Sample`、`RamUsage`、`GpuVendor`、`GpuTelemetry`、`LinuxGpuDevice`、`LinuxGpuTelemetry`、`NvmlTelemetry`、`HardwareInfo` を使用できます。JSON のキーと単位は [Python API リファレンス](python-api.md)、ネイティブメンバーや計算値との対応は[共通フィールド定義](https://github.com/ai-z/ai-z/blob/main/src/aiz/sdk/record_fields.h)にあります。プロセスの識別情報、CPU とメモリの値は `cpu` に、デバイスごとの値は `gpus` に格納されます。

同一サーバーのレスポンス本文を `InferenceSampler::sample(metrics, slots, timestamp)` に渡します。ライブ計測ではタイムスタンプを省略できます。再生用のタイムスタンプは単調増加である必要があります。入力の組み合わせが不正な場合は `std::invalid_argument` が送出されます。`toJson(record)` は既存のレコードを変換し、`metricsSnapshotJson()` は現在のスレッドで新しく計測します。

## ベンチマークの実行 {#run-a-benchmark}

`BenchmarkFilter::device`、`gpu`、`backend`、`metrics` を指定して項目を絞り込みます。`listBenchmarks(filter)` で利用可否を確認し、`benchmark(filter, progress, reportPath)` で実行します。コールバックは各項目の確認前に呼ばれ、1 から始まる番号、総数、デバイス、指標、バックエンドを受け取ります。例外を送出すると中止します。利用できない項目と失敗した測定にはエラー情報が付きます。任意の HTML レポートには新しいファイルパスを指定してください。

`BenchmarkFilter::category` で [テストのカテゴリー](benchmarks.md#choose-a-category) を 1 つ選びます。既定値は `basic` です。ほかに `inference`、`memory`、`projections`、`streaming`、`attention`、`blocks` を指定できます。検索結果と実行結果のどちらにも正規化された `category` と `metric` のキーが含まれます。別のカテゴリーの指標には一致しません。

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

射影では `value` に 1 行の GFLOPS、`summary` に全行数の結果が入ります。転送サイズの比較では `value` に測定中で最速の構成の速度、`summary` に全チャンクサイズの結果が入ります。

推論アプリでは PCI アドレスで GPU を照合し、実際の処理の前後でレイテンシーを測ります。ハードウェアベンチマークはデバイスが空いているときに実行します。ONNX の CPU MatMul テストでアプリと同じランタイムを使うには、初回のランタイム検出前に `AI_Z_ONNXRUNTIME_PATH` にライブラリの絶対パスを設定します。

## 推論のサンプル {#inference-examples}

インストールした SDK を使い、`examples/cpp` のサンプルを追加でビルドできます。CUDA 対応 LibTorch と CUDA Toolkit を用意し、`WITH_LIBTORCH` を有効にして `torch-monitor` を実行します。最初の可視 CUDA デバイスを PCI アドレスで照合し、250 ms 間隔で計測した場合と計測しない場合の同期行列積のレイテンシーを比較します。ONNX Runtime を使う場合は `WITH_ONNXRUNTIME` を有効にし、`ORT_INCLUDE_DIR` と `ORT_LIBRARY` でヘッダーとライブラリを指定します。2×2 の浮動小数点入力 `A`、`B` と出力 `Y` を持つ MatMul モデルを用意して `ort-session matmul.onnx` を実行します。`--cuda` を追加すると CPU フォールバックを無効にした CUDA セッションを検証できます。
