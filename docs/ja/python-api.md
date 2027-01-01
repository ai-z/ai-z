# Python API リファレンス

[ai-z パッケージ](python.md#install-the-library)から `aiz` をインポートします。以下のプロパティで測定値とデバイス情報を取得できます。センサーの欠損値は `None` の場合があります。ゼロや `False` も有効です。

## Metrics {#metrics}

`aiz.Metrics()` は複数のコレクターをまとめます。`prime()` で速度測定を初期化し、少なくとも 1 測定間隔待ってから `sample()` で辞書を取得します。測定値を取得できない場合も、以下のキーはすべて辞書に含まれます。ネイティブコレクターはスレッド単位で基準値を保持し、同じスレッドのインスタンス間で共有します。

| 辞書のキー | 型 | 測定値 |
| --- | --- | --- |
| `cpu_pct` | float または None | CPU 全体の使用率（%） |
| `cpu_max_core_pct` | float または None | 最も負荷の高い論理 CPU の使用率（%） |
| `ram` | `RamUsage` または None | システムメモリ |
| `gpus` | `GpuTelemetry` のリスト | デバイスごとのセンサー値 |
| `disk_read_mbps`, `disk_write_mbps` | float または None | ディスク読み書き速度（MiB/s） |
| `network_rx_mbps`, `network_tx_mbps` | float または None | ネットワーク送受信速度（MiB/s） |

戻り値の型は `MetricsSample` です。0.5.1 では `aiz.snapshot()` が同じキーで新しい測定値を取得します。`aiz.to_dict(value)` は再計測せずに既存のサンプルや個々のレコードを変換します。どちらも JSON に変換できる辞書を返し、数値はそのまま、ベンダー名は `Nvidia` などの文字列、欠損値や非有限値は `None` で表します。CLI の `--snapshot` は別の表示形式を使います。

## ベンチマーク {#benchmarks}

```text
aiz.list_benchmarks(*, device=None, gpu=None, backend=None, metrics=None, category="basic")
aiz.benchmark(*, device=None, gpu=None, backend=None, metrics=None,
              category="basic", progress=None, report_path=None)
```

`list_benchmarks` は `BenchmarkInfo` 辞書のリストを返します。負荷テストを実行せずに、ドライバーやランタイムを利用できるか確認します。`benchmark` は `BenchmarkResult` 辞書のリストを返します。利用可能なテストを順に実行し、ネイティブコードでのデバイス検出中と測定中は GIL を解放します。フィルターを省略すると基本テストを実行するため、システムに高い負荷がかかることがあります。[Python の使用例](python.md#run-benchmarks)も参照してください。

| フィルター | 指定できる値 |
| --- | --- |
| `device` | `"cpu"` または `"gpu"` |
| `gpu` | 0 から始まる AI-Z の GPU インデックス。指定すると `device="gpu"` が適用されます。 |
| `backend` | `CPU`、`CUDA`、`ROCm`（別名 `hip`）、`OpenCL`、`Vulkan`、`oneAPI` |
| `category` | [カテゴリー](benchmarks.md#choose-a-category) を 1 つ選びます。既定値は `basic` です。選択肢は `basic`、`inference`、`memory`、`projections`、`streaming`、`attention`、`blocks` です。 |
| `metrics` | 1 つ以上の名前を含むシーケンス。基本テストでは CPU は `memory` と `matmul`（ONNX Runtime）に対応します。GPU で利用できるテストはバックエンドによって異なり、`pcie`、`vram_read`、`vram_write`、`vram_copy`、`fp16`、`fp32`、`fp64`、`int8`、`int4`、`gemm_fp16`、`gemm_bf16`、`gemm_int8` があります。 |

名前の大文字と小文字は区別しません。すべてのフィルターが同時に適用されます。無効な名前を指定した場合や、`gpu` と `device="cpu"` を併用した場合は `ValueError` が発生します。有効な条件に一致する項目がない場合は `[]` が返ります。

各項目には `device`（例 `GPU 0`）、ハードウェア名 `name`、`backend`、判明している場合はバックエンドのバージョン `version`、`category`、`metric`、`unit`、`available`、`error` が含まれます。測定結果にはさらに `success`、数値 `value`、`tx_gbps`、`emulated`、`workload`、説明文 `summary` が含まれます。単位は GB/s、GFLOPS、GOPS のいずれかです。PCIe の場合、`value` は受信速度、`tx_gbps` は送信速度で、どちらも GB/s です。他のテストの `tx_gbps` は `None` です。負荷条件が同じ結果を比較してください。利用できないテストや失敗したテストでは `success=False`、`value=None` とエラーメッセージが返り、後続のテストは続行されます。

任意のコールバック `progress(current, total, device, metric, backend)` は選択した各項目の処理前に呼び出されます。件数は 1 から始まり、利用できないテストも含みます。例外を送出すると実行を中止できます。`report_path` に新しいファイルのパスを指定すると、テストを再実行せずに選択した結果を HTML に保存できます。既存のパスを指定すると `FileExistsError` が発生します。

`aiz.list_benchmarks(category="streaming")` が返す `metric` のキーで転送テストを絞り込みます。別のカテゴリーの指標には一致しません。射影では `value` が M = 1 の速度を、転送サイズの比較では測定中で最速の構成の速度を示します。`summary` に全条件の結果が入ります。

## CPU、RAM、I/O {#cpu-ram-and-io}

| 関数 | 戻り値 |
| --- | --- |
| `aiz.sample_cpu()` | 全体の使用率（0～100%）または `None` |
| `aiz.sample_cpu_max_core()` | コア別使用率の最大値（0～100%）または `None` |
| `aiz.sample_cpu_cores()` | 論理 CPU 番号と稼働率の辞書。各コアの初回は `None` で、基準値は `sample_cpu_max_core()` と独立しています。 |
| `aiz.sample_cpu_temperatures()` | 取得できた CPU パッケージ温度（°C）のリスト。取得できない場合は空リスト |
| `aiz.sample_ram()` | `used_gib`、`total_gib`、`used_pct` を持つ `RamUsage` または `None` |
| `aiz.sample_disk_read()`, `aiz.sample_disk_write()` | 読み取りまたは書き込み速度（MiB/s）、または `None` |
| `aiz.sample_network_rx()`, `aiz.sample_network_tx()` | 受信または送信速度（MiB/s）、または `None` |

I/O 関数を個別に使う場合は、同じ関数を時間を空けて 2 回呼び出します。最初の呼び出しで基準値を記録し、`None` を返します。各関数の基準値は `Metrics.sample()` とは独立しています。ディスク、ネットワーク、PCIe の方向別速度には互換性のため `_mbps` という名前を残しています。単位は MiB/s（毎秒 1,048,576 バイト）です。RAM は瞬時値です。

## GPU の検出 {#gpu-discovery}

| 関数 | 戻り値 |
| --- | --- |
| `aiz.gpu_count()` | 統合一覧のデバイス数 |
| `aiz.sample_gpu(index)` | 0 始まりの AI-Z インデックスに対応する `GpuTelemetry` または `None` |
| `aiz.sample_all_gpus()` | `GpuTelemetry` オブジェクトのリスト |
| `aiz.enumerate_gpus()` | Linux DRM 由来の `LinuxGpuDevice` オブジェクトのリスト |

統合一覧は NVML デバイスの後に残りの Linux DRM デバイスを並べます。可能なら `pci_slot_name` で照合します。`LinuxGpuDevice` は `index`、`name`、`vendor`、`driver`、`drm_card`、`sysfs_device_path`、`pci_slot_name` を持ちます。`GpuVendor` のメンバーは `Nvidia`、`Amd`、`Intel`、`Unknown` です。

## 計測セッション {#sampling-sessions}

`aiz.GpuSampler().sample()` は統合インデックス順に `GpuTelemetry` のリストを返します。区間の指標を求めるには同じサンプラーを再利用します。ハードウェアを変更したら作り直してください。`aiz.Metrics(gpu_sampler=sampler)` に渡すと `prime()` で GPU の基準値も取得します。通常の `Metrics()` は毎回 `sample_all_gpus()` を呼び出します。`aiz.dmon(interval=1.0, count=None)` は専用のサンプラーを作り、すぐに計測を始め、毎回リストを返します。間隔は秒単位の正の値、回数は正の整数で指定します。回数を省略すると計測を続けます。

`aiz.ProcessSampler().sample(limit=None)` は現在のユーザーのプロセスを CPU 使用率の降順で返します。サンプラーを再利用すると全コアに対する CPU 使用率を測定できます。初回の値はゼロです。非負の `limit` で行数を制限できます。`ProcessInfo` は `pid`、`name`、`cmdline`、`cpu_pct`、`ram_bytes`、`gpus` を持ちます。NVML または AMD DRM がデータを提供する場合、各 `ProcessGpuUsage` に `index`、`util_pct`、`vram_used_gib`、`gtt_used_gib` が含まれます。コマンドラインには機密情報が含まれる場合があり、プロセスは明示的に呼び出した場合のみ取得します。

`aiz.InferenceSampler().sample(metrics="", *, slots="", timestamp=None)` は vLLM、Radiance、llama.cpp の Prometheus `/metrics` テキストと、必要に応じて llama.cpp の `/slots` JSON を解析します。アプリからレスポンス本文を渡します。サーバーごとにサンプラーを作成します。リアルタイムの計測では `timestamp` を省略します。再生時は秒単位の有限値を指定し、毎回前の値より大きくしてください。リアルタイム計測と再生を切り替えると速度の基準値がリセットされます。時刻が無効な場合や、`slots` に vLLM または Radiance のメトリクスを組み合わせた場合は、`ValueError` が発生し、前回のサンプルは保持されます。認識できない入力には `None` を返します。レスポンスの欠落やカウンターのリセットにより、対応する速度の基準値がリセットされます。

`InferenceTelemetry` は `engine`、`source`、現在の `generation_tps` と `prompt_tps`、完了時の `last_generation_tps` と `last_prompt_tps` を返します。速度の単位はトークン/秒です。要求数は `active`、`queued`、`requests`、`preemptions`、トークン数は `prompt_tokens`、`output_tokens`、`context_used`、`context_size` です。キャッシュとデコードの項目は `kv_pct`、`kv_type`、`kv_max_tokens`、`kv_max_gib`、`prefix_hit_pct`、`draft_accepted_pct` です。`ttft_ms` は直近の区間の最初のトークンまでの時間です。`mean_first_ms`、`mean_token_ms`、`mean_queue_ms`、`mean_request_ms` は累積平均です。

## GpuTelemetry {#gputelemetry}

| 属性 | 意味 |
| --- | --- |
| `index`, `name`, `vendor`, `pci_slot_name` | 統合インデックス、デバイス識別情報、PCI アドレス |
| `source`, `pstate` | 主コレクターとパフォーマンス状態 |
| `util_pct`, `memory_activity_pct` | GPU とメモリコントローラーの稼働率（%） |
| `sm_active_pct` | 対応する NVIDIA GPU で連続計測後に取得した SM 稼働率（%） |
| `vram_used_gib`, `vram_total_gib` | VRAM 使用量と総容量（GiB） |
| `vram_util_pct` | 総 VRAM に占める使用量の割合（%） |
| `gpu_clock_mhz`, `mem_clock_mhz` | グラフィックスとメモリのクロック（MHz） |
| `temp_c`, `hotspot_c`, `memory_temp_c` | GPU、ジャンクション、メモリの温度（°C） |
| `power_watts`, `power_limit_watts`, `voltage_mv` | 消費電力、電力上限、電圧 |
| `power_average_watts`, `power_instant_watts`, `energy_mj` | 平均と瞬時の消費電力（W）、累積消費エネルギー（mJ） |
| `power_cap_ns`, `thermal_throttle_ns` | 電力と温度の制限が適用された累積時間（ナノ秒） |
| `sw_thermal_slowdown_ns`, `hw_thermal_slowdown_ns`, `hw_power_brake_ns` | ソフトウェアとハードウェアによる熱スロットリング、外部電源による制限の累積時間（ナノ秒） |
| `jpeg_util_pct`, `ofa_util_pct`, `video_clock_mhz` | JPEG とオプティカルフローエンジンの稼働率（パーセント）、ビデオクロック周波数（MHz） |
| `pcie_replay_count`, `bar1_used_bytes`, `bar1_total_bytes` | リセット以降の PCIe 再送回数と BAR1 の使用量、総容量（バイト） |
| `fan_rpm`, `fan_pct`, `throttled` | ファン回転数、デューティ比、スロットリングフラグ |
| `video_activity_pct`, `encoder_util_pct`, `decoder_util_pct` | 統合または個別のマルチメディア稼働率 |
| `client_busy_pct` | 読み取り可能な Intel DRM クライアントのうち、最も稼働率が高いエンジンクラスの使用率（%） |
| `compute_util_pct`, `render_util_pct`, `copy_util_pct`, `media_enhancement_util_pct`, `three_d_util_pct` | 各クラスで最も稼働しているエンジンまたはグループの稼働率（%） |
| `eu_active_pct`, `eu_stall_pct`, `eu_idle_pct` | プロファイリング時の EU 稼働、ストール、アイドルの時間割合（%） |
| `memory_bandwidth_pct` | 読み書き帯域幅の合計がピーク値に占める割合（%） |
| `memory_read_mbps`, `memory_write_mbps`, `xe_link_rx_mbps`, `xe_link_tx_mbps` | メモリと Xe Link のスループット（MB/s） |
| `board_temp_c`, `regulator_temp_c` | ボードと電圧レギュレーターの温度（°C） |
| `package_power_watts`, `package_energy_mj` | GPU パッケージの電力（W）と累積消費エネルギー（mJ） |
| `power_burst_watts`, `power_peak_watts` | バーストとピークの電力上限（W） |
| `power_max_limit_watts` | カードに設定できる電力上限の最大値（W） |
| `vram_free_gib` | 空きビデオメモリ（GiB） |
| `throttle_reason` | GPU クロックの制限要因 |
| `engine_util_pct`, `xe_link_mbps`, `ras_errors` | エンジン稼働率（%）、ポート別レート（MB/s）、RAS エラー数（整数）の辞書。利用できないカウンターのキーは含まれません。 |
| `engine_source` | DRM クライアントなら `clients`、デバイスカウンターなら `device`、取得できない場合は `None` |
| `offline_memory_pages`, `ecc_enabled`, `device_health` | オフラインのメモリページ数、現在の ECC モード、デバイスの健全性 |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC、ファブリック、DCLK の周波数（MHz） |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC とメモリの電圧（mV） |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | グラフィックス、SoC、メモリの電圧レギュレーターの温度（°C） |
| `visible_vram_used_gib`, `visible_vram_total_gib` | VRAM のうち CPU から見える領域の使用量と総容量（GiB） |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD ファームウェアの総サンプル数と、PROCHOT、パッケージ電力、ソケット温度、電圧レギュレーター温度、HBM 温度による制限が作動したサイクル数 |
| `gtt_used_gib`, `gtt_total_gib` | GPU にマップしたシステムメモリ（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | ECC エラー数 |
| `pcie_link_gen`, `pcie_link_width` | ネゴシエーション後の PCIe 世代とレーン数 |
| `pcie_rx_mbps`, `pcie_tx_mbps` | 方向別スループット（MiB/s） |
| `pcie_permission_denied`, `pcie_link_note` | トラフィックのアクセス拒否フラグとリンク情報が得られない場合の診断テキスト |
| `pcie_capacity_gbps`, `pcie_total_gbps` | 片方向のリンク容量と実測の双方向合計スループット（10 進 GB/s） |
| `pcie_estimated`, `pcie_status` | 推定フラグと[カウンターの可用性](custom-views/index.md#pcie-readings) |
| `pcie_load_pct`, `pcie_load_estimated` | 負荷の高い方向の使用率（%）と推定フラグ。双方向合計だけの場合は下限の推定値。 |

[Intel EU プロファイリング](cli.md#gpu-monitoring)を使うには、Python の起動前に `ZET_ENABLE_METRICS=1` を設定してください。AI-Z は Level Zero のメトリックストリームを直接読み取ります。取得できない割合は `None` になります。Python バインディングではプロセスの環境を変更せず、CLI の `intelEuProfiling` 設定は使用しません。

## HardwareInfo {#hardwareinfo}

`aiz.probe_hardware()` と `aiz.HardwareInfo.probe()` はハードウェアレポートを返します。`to_lines()` で表示するか属性を直接読み取ります。

```python
import aiz

hw = aiz.probe_hardware()
print(hw.cpu_name, hw.cpu_logical_cores)
for line in hw.per_gpu_lines:
    print(line)
```

| グループ | 属性 |
| --- | --- |
| システム | `os_pretty`, `kernel_version`, `ram_summary`, `npu_summary`, `per_nic_lines`, `per_disk_lines`, `per_npu_lines` |
| CPU | `cpu_name`, `cpu_physical_cores`, `cpu_logical_cores`, `cpu_cache_l1`, `cpu_cache_l2`, `cpu_cache_l3`, `cpu_instructions` |
| GPU | `gpu_name`, `gpu_driver`, `vram_summary`, `per_gpu_lines` |
| ランタイム | `cuda_version`, `nvml_version`, `rocm_version`, `opencl_version`, `vulkan_version` |

## ベンダー別の関数 {#vendor-functions}

`aiz.nvml_gpu_count()` と `aiz.rocm_gpu_count()` はベンダーごとのデバイス数を返し、ライブラリが使えない場合は `None` を返します。`aiz.nvml_read_gpu_name(index)` は名前または `None`、`aiz.nvml_read_telemetry(index)` は `NvmlTelemetry` または `None` を返します。両方の読み取り関数に NVML インデックスを渡します。

`NvmlTelemetry` は `gpu_util_pct`、`mem_util_pct`、`mem_used_gib`、`mem_total_gib`、`power_watts`、`temp_c`、`pstate`、`encoder_util_pct`、`decoder_util_pct`、`gpu_clock_mhz`、`mem_clock_mhz` を持ちます。ここで `mem_util_pct` はメモリの稼働率です。占有率は GiB 単位の使用量と総容量から計算します。

NVML の追加仕様はメジャー番号とマイナー番号の組 `compute_capability`、`multiprocessor_count`、`mem_transfer_rate_mts`、`mem_bus_width_bits`、`max_mem_bandwidth_gbps`（GB/s）、`max_power_limit_watts` です。

`NvmlTelemetry` と `GpuTelemetry` の両方で上表の NVIDIA カウンターを取得できます。未対応の項目は `None` になります。累積カウンターの読み方は [GPU の監視](cli.md#gpu-monitoring)を参照してください。

バインディングには `value`、`unit`、`label` を持つ `Sample` と、Linux センサーのフィールドを持つ `LinuxGpuTelemetry` もあります。統合 GPU 関数は `GpuTelemetry` を返します。
