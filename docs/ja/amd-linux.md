# Linux での AMD GPU の利用

`ai-z --snapshot` でドライバーが提供するセンサーを確認します。対話式の監視は [DMON ガイド](custom-views/index.md#gpu-board-sensors)をご覧ください。

## 測定値の取得方法 {#how-ai-z-gets-a-reading}

Linux DRM カードを列挙し、PCI アドレスで AMD デバイスを照合します。混在環境では NVML デバイスの後、残りの DRM デバイスをカード番号順に並べます。実行をまたぐ識別には PCI アドレスを使います。

まず [AMD SMI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/reference/amdsmi-cpp-api/functions.html) を試し、不足する使用率、VRAM、電力、温度を旧 ROCm SMI で補えます。残りは Linux `amdgpu` の sysfs、hwmon、認識可能なファームウェアテーブルから補います。ソース文字列は主コレクターを示します。1 サンプルに複数の情報源が含まれる場合があり、ゼロも有効です。

`ai-z dmon -s ubalhx -c 2 --csv` で 2 回のサンプルを比較できます。電力の平均期間はデバイスによって異なります。クロックが複数ある場合は最初に取得できた値を使います。ドライバーがエンジン別の稼働率だけを返す場合、JPEG と VCN ではそれぞれ最も稼働率の高いエンジンの値を使います。動画全体の稼働率とエンコーダーおよびデコーダーの個別の値は区別します。

ファームウェアのサイクル数を取得できる GPU では、`ppt` の増分を `samples` の増分で割り、100 を掛けるとパッケージ電力制限が作動したサンプルの割合をパーセントで求められます。同じ GPU で比較し、カウンターがリセットされた区間や `samples` の増分が正でない区間は除いてください。1 サイクルの長さは一定ではありません。取得できる項目は GPU のドライバーとファームウェアに依存します。

### ビルドオプション {#build-options}

Linux の新規ビルドでは両方とも既定で有効です。既存のビルドで有効にするにはリポジトリのルートで次を実行します。

```sh
cmake -S . -B build -DAI_Z_ENABLE_AMD_SMI=ON -DAI_Z_ENABLE_HIP=ON
cmake --build build --parallel 4 --config Release
```

- `AI_Z_ENABLE_AMD_SMI` は互換性のある `amd_smi/amdsmi.h` を探します。実行時にはメジャーバージョンの一致する `libamd_smi.so` を読み込みます。
- `AI_Z_ENABLE_HIP` はビルド環境に ROCm 開発ヘッダーがなくても **ROCm** 列を追加します。ホスト転送には `libamdhip64.so`、算術、VRAM、デコード、層の配置、量子化 GEMV、アテンションにはさらに対応する `libhiprtc.so` が必要です。GEMM とプリフィルは HIP ランタイムのディレクトリの `librocblas.so` を使い、HIPRTC は不要です。

ROCm なしでも起動できます。HIP ローダーは絶対パスの `ROCM_PATH`、システムのライブラリ検索パス、`/opt/rocm/lib` を確認します。ベンチマーク、Linux の監視、プロセス集計に AMD SMI ヘッダーは必須ではありません。

## プロセス {#processes}

**F5** または **P** で現在のユーザーが所有し参照できるプロセスを表示します。幅を広げると GPU にマップしたシステムメモリ（GTT）が見えます。2 枚のカードを使う PID は 2 行に出る場合があります。`/proc/<pid>/fdinfo` の [DRM クライアント統計](https://docs.kernel.org/gpu/drm-usage-stats.html)から同一クライアントの重複記述子を一度だけ数え、VRAM と GTT は割り当て量より常駐量を優先します。共有領域は複数のクライアントに計上され、デバイス合計と異なる場合があります。

GPU 稼働率には有効なサンプルが 2 つ必要です。グラフィックスと計算エンジンの時間差と報告された処理能力から算出します。重複し得るので負荷の高い方を表示します。カウンターの欠損時やリセット時は取得できません。

## JSON 出力 {#json-export}

`--snapshot` は整形した文字列を出力し、取得できない値を省略します。GPU 項目には取得できれば `device_name`、`pci_slot`、`source` が含まれます。

| フィールド | 意味 |
| --- | --- |
| `gpu_util`, `memory_activity` | GPU とメモリコントローラーの稼働率（%） |
| `vram_used`, `vram_total`, `vram_util` | VRAM（GiB）と占有率。従来の占有率フィールド `mem_util` も保持 |
| `gpu_clock`, `mem_clock`, `pstate` | グラフィックスとメモリのクロック（MHz）、性能状態またはポリシー |
| `temp`, `hotspot_temp`, `memory_temp` | GPU、ジャンクション、VRAM 温度（°C） |
| `power_draw`, `power_limit`, `voltage` | 消費電力と現在の上限（W）、グラフィックス電圧（mV） |
| `fan_rpm`, `fan_speed` | 回転数（RPM）と PWM デューティ比（%） |
| `throttled` | ファームウェアのスロットリングマスクが非ゼロかどうか。この値だけでは過熱の診断は不可 |
| `video_activity`, `encoder_util`, `decoder_util` | 動画処理全体と個別に報告される各エンジンの稼働率 |
| `soc_clock`, `fabric_clock`, `dclk` | SoC、ファブリック、DCLK の周波数（MHz） |
| `soc_voltage`, `mem_voltage` | SoC とメモリの電圧（mV） |
| `vr_gfx_temp`, `vr_soc_temp`, `vr_mem_temp` | グラフィックス、SoC、メモリの電圧レギュレーターの温度（°C） |
| `visible_vram_used`, `visible_vram_total` | VRAM のうち CPU から見える領域の使用量と総容量（GiB） |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD ファームウェアの総サンプル数と、PROCHOT、パッケージ電力、ソケット温度、電圧レギュレーター温度、HBM 温度による制限が作動したサイクル数 |
| `power_average`, `power_instant`, `energy` | 平均と瞬時の消費電力（W）、累積消費エネルギー（mJ） |
| `jpeg_util`, `video_clock` | JPEG エンジンの稼働率（パーセント）とビデオ VCLK の周波数（MHz） |
| `pcie_replay_count` | PCIe の累積再送回数 |
| `gtt_used`, `gtt_total` | グラフィックス変換テーブル（GTT）メモリ（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | AMD SMI または利用可能なメモリコントローラーの RAS カウンターの値 |
| `pcie_gen`, `pcie_width`, `pcie_capacity` | 現在のリンクと片方向の理論帯域幅（GB/s） |
| `pcie_rx`, `pcie_tx`, `pcie_total`, `pcie_status` | 取得可能な転送量と制限は [PCIe ガイド](custom-views/index.md#pcie-readings)を参照 |

## Python での計測 {#python-readings}

`aiz.sample_gpu(index)` と `aiz.sample_all_gpus()` は数値を返し、センサーが使えなければ `None` です。ゼロと `False` は有効です。DRM カード順の `aiz.enumerate_gpus()` とは `pci_slot_name` で照合します。統合サンプラーは NVML デバイスを先に並べます。

| その他のセンサー属性 | 単位または意味 |
| --- | --- |
| `gpu_clock_mhz`, `mem_clock_mhz` | クロック（MHz） |
| `memory_activity_pct` | メモリコントローラー稼働率（%）。VRAM 確保量とは独立 |
| `hotspot_c`, `memory_temp_c` | ジャンクションと VRAM 温度（°C） |
| `power_limit_watts`, `voltage_mv` | 現在の電力上限とグラフィックス電圧 |
| `fan_rpm`, `fan_pct` | ファン回転数と PWM デューティ比 |
| `throttled` | スロットリングマスクが非ゼロかを示す真偽値 |
| `video_activity_pct`, `encoder_util_pct`, `decoder_util_pct` | マルチメディア全体と取得可能なエンジン別の稼働率 |
| `soc_clock_mhz`, `fabric_clock_mhz`, `dclk_mhz` | SoC、ファブリック、DCLK の周波数（MHz） |
| `soc_voltage_mv`, `mem_voltage_mv` | SoC とメモリの電圧（mV） |
| `vr_gfx_temp_c`, `vr_soc_temp_c`, `vr_mem_temp_c` | グラフィックス、SoC、メモリの電圧レギュレーターの温度（°C） |
| `visible_vram_used_gib`, `visible_vram_total_gib` | VRAM のうち CPU から見える領域の使用量と総容量（GiB） |
| `sample_cycles`, `prochot_cycles`, `ppt_cycles`, `socket_thermal_cycles`, `vr_thermal_cycles`, `hbm_thermal_cycles` | AMD ファームウェアの総サンプル数と、PROCHOT、パッケージ電力、ソケット温度、電圧レギュレーター温度、HBM 温度による制限が作動したサイクル数 |
| `power_average_watts`, `power_instant_watts`, `energy_mj` | 平均と瞬時の消費電力（W）、累積消費エネルギー（mJ） |
| `jpeg_util_pct`, `video_clock_mhz` | JPEG エンジンの稼働率（パーセント）とビデオ VCLK の周波数（MHz） |
| `pcie_replay_count` | PCIe の累積再送回数 |
| `gtt_used_gib`, `gtt_total_gib` | GPU にマップしたシステムメモリ（GiB） |
| `ecc_correctable`, `ecc_uncorrectable`, `ecc_deferred` | デバイスまたはメモリコントローラーのエラー数 |
| `pcie_link_gen`, `pcie_link_width`, `pcie_capacity_gbps` | 確立したリンクと方向別の理論帯域幅（10 進 GB/s） |
| `pcie_rx_mbps`, `pcie_tx_mbps` | 方向別の速度。単位は MiB/s（毎秒 1,048,576 バイト） |
| `pcie_total_gbps`, `pcie_estimated`, `pcie_status` | 双方向合計（10 進 GB/s）、推定フラグ、カウンターの可用性 |

`pcie_bw` の読み取り中にパケット数を測る Linux ドライバーでは 1 回の測定に GPU ごとに約 1 秒かかる場合があります。

## ROCm ベンチマーク {#rocm-benchmarks}

**F3** で **ROCm** 列を選ぶか `ai-z --bench-report` を実行します。AMD HIP ランタイムを使い、詳細行とレポートには **ROCm HIP** と表示されます。

Vulkan しか見えない場合は **D** で無効なセルを選び、理由を確認します。`rocminfo` で現在のユーザーがカードにアクセスできること、`HIP_VISIBLE_DEVICES` と `ROCR_VISIBLE_DEVICES` にカードが含まれることを確認します。PCI アドレスの一意な一致が必要です。旧パッケージではビルド時に ROCm ヘッダーがないと HIP 列が省かれる場合があります。ソースビルド後は `./build/ai-z` で起動します。

OpenCL は別の列です。Linux では ROCm の OpenCL ヘッダーを使えます。システムのローダーがプラットフォームを検出できない場合、ROCm ライブラリディレクトリと `opencl` サブディレクトリで AMD の単体版 `libamdocl64.so` も探します。明示した ICD が優先されます。

ホスト転送テストは固定メモリを双方向にコピーし、戻ったバイトを検証します。RX はホストから GPU、TX は逆方向です。ライブ PCIe カウンターのない Radeon AI PRO R9700 でも動作します。実際に転送するため他の処理と競合する場合があります。

VRAM Read、Write、Copy は GPU 上に 256 MiB のバッファーを確保します。必要なバッファーをすべて確保できない場合、HIP は 128 MiB で再試行します。Read と Write は各 1 回分、Copy は一方から読み他方に書いた両方のバイトを数えます。HIP イベントで計時し、最後にサンプル値を検証します。

FP16、FP32、FP64 は融合積和のスループット、INT4 と INT8 はパックされた符号付き内積を測ります。コンパイラーがパック命令を生成できず各要素を展開する場合は星印が付きます。乗算と加算は別々に数えます。コンパイルと予備実行を除外し結果も検証します。生成されたカーネルの速度は行列演算の公称ピークやモデルの推論速度とは異なり得ます。

テストビルドで検出可能な AMD GPU の HIP を確認するには `AI_Z_TEST_HIP=1 ctest --test-dir build -C Release --output-on-failure` を実行します。通常のテストは模擬センサー値を使うので GPU は不要です。
