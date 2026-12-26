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
| `disk_read_mbps`, `disk_write_mbps` | float または None | ディスク読み書き速度（MB/s） |
| `network_rx_mbps`, `network_tx_mbps` | float または None | ネットワーク送受信速度（MB/s） |

## CPU、RAM、I/O {#cpu-ram-and-io}

| 関数 | 戻り値 |
| --- | --- |
| `aiz.sample_cpu()` | 全体の使用率（0～100%）または `None` |
| `aiz.sample_cpu_max_core()` | コア別使用率の最大値（0～100%）または `None` |
| `aiz.sample_ram()` | `used_gib`、`total_gib`、`used_pct` を持つ `RamUsage` または `None` |
| `aiz.sample_disk_read()`, `aiz.sample_disk_write()` | 読み取りまたは書き込み速度（MB/s）、または `None` |
| `aiz.sample_network_rx()`, `aiz.sample_network_tx()` | 受信または送信速度（MB/s）、または `None` |

速度を個別に測る場合は各関数を一度呼び、それぞれの基準値を設定します。RAM は瞬時値です。

## GPU の検出 {#gpu-discovery}

| 関数 | 戻り値 |
| --- | --- |
| `aiz.gpu_count()` | 統合一覧のデバイス数 |
| `aiz.sample_gpu(index)` | 0 始まりの AI-Z インデックスに対応する `GpuTelemetry` または `None` |
| `aiz.sample_all_gpus()` | `GpuTelemetry` オブジェクトのリスト |
| `aiz.enumerate_gpus()` | Linux DRM 由来の `LinuxGpuDevice` オブジェクトのリスト |

統合一覧は NVML デバイスの後に残りの Linux DRM デバイスを並べます。可能なら `pci_slot_name` で照合します。`LinuxGpuDevice` は `index`、`name`、`vendor`、`driver`、`drm_card`、`sysfs_device_path`、`pci_slot_name` を持ちます。`GpuVendor` のメンバーは `Nvidia`、`Amd`、`Intel`、`Unknown` です。

## GpuTelemetry {#gputelemetry}

| 属性 | 意味 |
| --- | --- |
| `index`, `name`, `vendor`, `pci_slot_name` | 統合インデックス、デバイス識別情報、PCI アドレス |
| `source`, `pstate` | 主コレクターとパフォーマンス状態 |
| `util_pct`, `memory_activity_pct` | GPU とメモリコントローラーの稼働率（%） |
| `vram_used_gib`, `vram_total_gib` | VRAM 使用量と総容量（GiB） |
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
| `offline_memory_pages`, `ecc_enabled`, `device_health` | オフラインのメモリページ数、現在の ECC モード、デバイスの健全性 |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC、ファブリック、DCLK の周波数（MHz） |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC とメモリの電圧（mV） |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | グラフィックス、SoC、メモリの電圧レギュレーターの温度（°C） |
| `visible_vram_used_gib`, `visible_vram_total_gib` | VRAM のうち CPU から見える領域の使用量と総容量（GiB） |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD ファームウェアの総サンプル数と、PROCHOT、パッケージ電力、ソケット温度、電圧レギュレーター温度、HBM 温度による制限が作動したサイクル数 |
| `gtt_used_gib`, `gtt_total_gib` | GPU にマップしたシステムメモリ（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | ECC エラー数 |
| `pcie_link_gen`, `pcie_link_width` | ネゴシエーション後の PCIe 世代とレーン数 |
| `pcie_rx_mbps`, `pcie_tx_mbps` | 方向別スループット（AI-Z MB/s） |
| `pcie_capacity_gbps`, `pcie_total_gbps` | 片方向のリンク容量と実測の双方向合計スループット（10 進 GB/s） |
| `pcie_estimated`, `pcie_status` | 推定フラグと[カウンターの可用性](custom-views/index.md#pcie-readings) |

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
| システム | `os_pretty`, `kernel_version`, `ram_summary`, `npu_summary` |
| CPU | `cpu_name`, `cpu_physical_cores`, `cpu_logical_cores`, `cpu_cache_l1`, `cpu_cache_l2`, `cpu_cache_l3` |
| GPU | `gpu_name`, `gpu_driver`, `vram_summary`, `per_gpu_lines` |
| ランタイム | `cuda_version`, `nvml_version`, `rocm_version`, `opencl_version`, `vulkan_version` |

## ベンダー別の関数 {#vendor-functions}

`aiz.nvml_gpu_count()` と `aiz.rocm_gpu_count()` はベンダーごとのデバイス数を返し、ライブラリが使えない場合は `None` を返します。`aiz.nvml_read_gpu_name(index)` は名前または `None`、`aiz.nvml_read_telemetry(index)` は `NvmlTelemetry` または `None` を返します。両方の読み取り関数に NVML インデックスを渡します。

`NvmlTelemetry` は `gpu_util_pct`、`mem_util_pct`、`mem_used_gib`、`mem_total_gib`、`power_watts`、`temp_c`、`pstate`、`encoder_util_pct`、`decoder_util_pct`、`gpu_clock_mhz`、`mem_clock_mhz` を持ちます。ここで `mem_util_pct` はメモリの稼働率です。占有率は GiB 単位の使用量と総容量から計算します。

`NvmlTelemetry` と `GpuTelemetry` の両方で上表の NVIDIA カウンターを取得できます。未対応の項目は `None` になります。累積カウンターの読み方は [GPU の監視](cli.md#gpu-monitoring)を参照してください。

バインディングには `value`、`unit`、`label` を持つ `Sample` と、Linux センサーのフィールドを持つ `LinuxGpuTelemetry` もあります。統合 GPU 関数は `GpuTelemetry` を返します。
