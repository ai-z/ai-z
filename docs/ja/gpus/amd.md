# AMD GPU

処理の実行中に DMON で GPU 稼働率、VRAM 使用量、消費電力、クロック制限を比較できます。AI-Z は利用できる AMD センサーを自動で読み取ります。列が空欄のままなら、[取得できる項目を増やす](#enable-more-readings)をご覧ください。

## 負荷の確認 {#check-a-workload}

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s pucmfb -c 5 -d 1
```

最初のコマンドで GPU 番号を確認します。2 番目のコマンドの `0` を AMD GPU の番号に置き換えると、1 秒間隔で 5 回測定できます。ハイフン（`-`）は値を取得できなかったことを示します。ゼロは実測値です。

`util`、`mem`、`vram` を見比べてください。例えば、リクエストの合間にメモリコントローラーの稼働率が 0% まで下がっても、モデルが VRAM の 93% を占めたままのことがあります。Linux のダッシュボードでは **F5** で VRAM を使用している [GPU プロセス](../processes.md)を確認できます。

## クロック低下の調査 {#investigate-a-clock-drop}

```sh
ai-z dmon -i 0 -s cpbvh -c 5 -d 1 --csv
```

`pclk` が下がったら、`pwr` を `limit` と比較し、`gtemp`、`hot`、`mtemp` を確認します。`throt` が 1 なら、ファームウェアが何らかの制限の作動を報告しています。このフラグだけでは GPU が過熱したかどうかは分かりません。

Linux ではグループ `h` で、測定の合間に短時間だけ作動した制限も確認できます。同じ GPU の連続する 2 行を比較します。`samples` が 1,000、`ppt` が 150 増えていれば、**ファームウェアのサンプルの 15%** でパッケージ電力制限が作動していました。カウンターがリセットされた区間や `samples` が増えていない区間は除いてください。1 サイクルの長さは一定ではありません。

## 取得できる項目を増やす {#enable-more-readings}

AMD センサーの測定に AI-Z のプロファイリング設定は不要です。[AMD メトリック一覧](#amd-metric-reference)から表示する列を選びます。取得できる値は GPU、ドライバー、ファームウェア、権限、AI-Z のビルド構成によって異なります。

### Linux のドライバーとファームウェア {#linux-driver-and-firmware}

まず通常のユーザー権限で実行します。Linux では ROCm がなくても `amdgpu` ドライバーからセンサーの値を取得できます。

```sh
ai-z --snapshot
ai-z dmon -i 0 -s uaehtlx -c 3 -d 1 --csv
```

スナップショットで対象 GPU の `pci_slot` と `source` を確認します。AI-Z はまず `amd-smi` を試し、取得できなかった基本項目を旧版の `rocm-smi` で補います。残りはハードウェアモニターやファームウェアテーブルを含む `amdgpu-sysfs` から補います。スナップショットには主な取得元だけが表示されますが、1 回の測定で 3 つの取得元を併用することがあります。

グループ `h` や PCIe 転送速度が空欄のままなら、以下の `0000:01:00.0` をその PCI アドレスに置き換えてください。AI-Z の GPU 番号と Linux のカード番号は異なる場合があります。

```sh
gpu=/sys/bus/pci/devices/0000:01:00.0
readlink "$gpu/driver"
ls -l "$gpu/" | grep -E 'gpu_metrics|pcie_bw|hwmon|ras'
od -An -tu1 -j2 -N2 "$gpu/gpu_metrics"
```

ドライバーのリンク先の末尾が `amdgpu` であることを確認します。最後のコマンドは[ファームウェアテーブル](https://docs.kernel.org/gpu/amdgpu/thermal.html#gpu-metrics)の形式とリビジョンを読み取ります。例えば `1 3` は v1.3 です。v1 系列では v1.4 で PCIe の送受信合計、v1.5 で JPEG 稼働率、v1.6 でグループ `h` のカウンターが加わりました。対応するバージョンでも一部の値を取得できない場合があります。

例えば、v1.3 を使い `pcie_bw` ファイルがない Radeon AI PRO R9700 では、DMON に Gen4 x16 のリンクと `No traffic counters` が同時に表示されることがあります。権限を変えてもこれらのカウンターは追加されません。

### Linux の AMD SMI とアクセス権 {#linux-amd-smi-and-permissions}

デバイス全体の ECC エラー件数や追加のボードセンサーの値を取得するには、ドライバーに合った [AMD SMI をインストール](https://rocm.docs.amd.com/projects/amdsmi/en/latest/install/install.html)してください。[AMD SMI CLI](https://rocm.docs.amd.com/projects/amdsmi/en/latest/how-to/amdsmi-cli-tool.html) があれば、`pci_slot` と一致する **BDF** を探し、以下のコマンドにそのアドレスを指定します。AI-Z はライブラリを直接読み込みます。

```sh
amd-smi list
amd-smi metric -g 0000:01:00.0
```

- **AMD SMI が動作しているのに AI-Z が別の取得元を使う場合。** [ソースからビルド](../amd-linux.md#build-options)する場合は `amd_smi/amdsmi.h` を含むヘッダーをインストールし、`-DAI_Z_ENABLE_AMD_SMI=ON` を指定して CMake の出力に `AMD SMI headers:` があるか確認します。再ビルドし、`./build/ai-z --snapshot` の出力に `amd-smi` があるか確認してください。AI-Z はシステムのライブラリ検索パスと `/opt/rocm/lib` からメジャーバージョンが一致する `libamd_smi.so` を探します。
- **AMD SMI がアクセスエラーを返す場合。** `id -nG` の結果を `ls -l /dev/dri /dev/kfd` に表示される所有者やグループと比較します。デバイスへのアクセス権が足りない場合は、ホストの構成に応じてアカウントに必要な [GPU アクセス権](https://rocm.docs.amd.com/en/latest/install/rocm.html)を付与するよう管理者に依頼してください。通常は `render` と `video` グループを使います。いったんログアウトしてからログインし、通常のユーザー権限で両方の確認を繰り返します。
- **DMON の `pcie_mode` に `Permission denied` と表示される場合。** 上記の `gpu_metrics` と `pcie_bw` ファイルの読み取り権限を確認してください。デバイスのグループに所属していても sysfs のアクセス制限は適用されます。

### Windows の ADLX {#windows-adlx}

[AMD ディスプレイドライバー](https://www.amd.com/en/support/download/drivers.html)をインストールし、ADLX 対応の AI-Z ビルドを使います。対象 GPU の `hot`、`mtemp`、`rpm`、`volt` を確認します。

```powershell
ai-z dmon -i 0 -s pfcxl -c 3 -d 1 --csv
```

`amdadlx64.dll` はドライバーに含まれます。[ソースからビルド](../installation.md#build-from-source)する場合は、[ADLX SDK](https://gpuopen.com/adlx/) をダウンロードし、Windows 用の CMake コマンドに `-DAI_Z_ADLX_ROOT=C:/src/ADLX` を追加します。`SDK/Include` を含むディレクトリを指定してください。出力で `ADLX headers found` を確認してから再ビルドし、`.\build\Release\ai-z.exe` で上記のコマンドを再実行します。

ADLX は GPU 稼働率、クロック、VRAM、PCIe リンク情報、消費電力も提供できます。AI-Z は取得できる場合、メモリを含むボード全体の消費電力を優先します。Windows では ADLX がなくても一部の基本項目を取得できます。AI-Z が AMD のファームウェアサイクル数とリアルタイムの PCIe 転送速度を取得できるのは Linux のみです。

## AMD メトリック一覧 {#amd-metric-reference}

グループの文字を組み合わせて [`ai-z dmon -s`](../cli.md#gpu-monitoring) に指定します。以下の表は AI-Z が AMD GPU から取得または計算できる列です。各 GPU が提供するのはその一部です。`-s all` には他社向けの項目も含まれます。

Linux のダッシュボードでは **3** で DMON を開き、**Tab** で GPU を選択し、**V** で表示する列を選びます。表示対象の GPU から値を取得するまで、その列は非表示となり、スイッチはグレーになります。

### GPU とメディアエンジン {#gpu-and-media-engines}

AI-Z は動画処理全体の稼働率を `vid` に表示します。AMD のコレクターでは `enc` と `dec` は空欄のままです。エンジン別の値しか取得できない場合、AI-Z は種類ごとに最も稼働率の高いエンジンの値を使います。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `u` | `util` | % | GPU が稼働していた時間の割合。 |
| `u` | `vid` | % | マルチメディア処理全体または Video Core Next（VCN）の稼働率。 |
| `a` | `jpeg` | % | JPEG エンジンの稼働率。 |

### VRAM とシステムメモリ {#vram-and-system-memory}

CPU からアクセスできる VRAM は VRAM 総容量の一部です。GPU は Graphics Translation Table（GTT）を介してシステムメモリを利用できます。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `u` | `mem` | % | メモリコントローラーの稼働率。 |
| `m` | `used` | MiB | 使用中の VRAM 容量。 |
| `m` | `total` | MiB | ドライバーが報告する VRAM 総容量。 |
| `m` | `vram` | % | VRAM 総容量に対する使用量の割合。 |
| `i` | `free` | MiB | VRAM 総容量から使用量を引いた空き容量。AMD GPU でも AI-Z が計算します。 |
| `x` | `visused` | MiB | CPU からアクセスできる VRAM の使用量。 |
| `x` | `vistotal` | MiB | CPU からアクセスできる VRAM の総容量。 |
| `x` | `gtt` | MiB | GTT 経由で使用中のシステムメモリ。 |
| `x` | `gtttotal` | MiB | GTT の総容量。 |

### クロックと冷却 {#clocks-and-cooling}

同じ種類のクロックが複数ある場合、AI-Z は最初に取得できた値を使います。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | グラフィックスクロック。 |
| `c` | `mclk` | MHz | メモリクロック。 |
| `a` | `vclk` | MHz | 動画エンジンのクロック（VCLK）。 |
| `x` | `dclk` | MHz | 動画エンジンの DCLK。 |
| `x` | `socclk` | MHz | システムオンチップ（SoC）のクロック。 |
| `x` | `fclk` | MHz | ファブリッククロック。 |
| `b` | `pstate` | — | パフォーマンス状態または `auto` などのポリシー。 |
| `p` | `gtemp` | °C | GPU 温度。通常はエッジセンサーの値。 |
| `p` | `hot` | °C | ホットスポット温度（ジャンクション温度）。 |
| `p` | `mtemp` | °C | VRAM 温度。 |
| `x` | `vrgfx` | °C | グラフィックス用電圧レギュレーターの温度。 |
| `x` | `vrsoc` | °C | SoC 用電圧レギュレーターの温度。 |
| `x` | `vrmem` | °C | メモリ用電圧レギュレーターの温度。 |
| `f` | `fan` | % | ファン制御信号の PWM デューティ比。 |
| `f` | `rpm` | RPM | ファンの実測回転数。 |

### 電力と電圧 {#power-and-voltage}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `p` | `pwr` | W | 主な電力測定値。Linux では取得できれば平均電力を優先します。 |
| `b` | `limit` | W | 設定された電力上限。 |
| `b` | `avgpwr` | W | デバイスの測定期間内の平均電力。 |
| `b` | `instpwr` | W | 瞬時電力。 |
| `b` | `energy` | mJ | 累積消費エネルギー。連続する測定値の差を 1,000 で割るとジュールに換算できます。リセットを含む区間は除きます。 |
| `x` | `volt` | mV | グラフィックスコアの電圧。 |
| `x` | `socvolt` | mV | SoC 電圧。 |
| `x` | `memvolt` | mV | メモリ電圧。 |

### ファームウェアによる制限 {#firmware-limits}

グループ `h` はファームウェアのサンプリングサイクル数を示します。[連続する測定値の差](#investigate-a-clock-drop)から、制限が作動したサンプルの割合を求められます。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `v` | `throt` | 0/1 | ファームウェアのスロットリングフラグが 1 つでも立っているかどうか。 |
| `h` | `samples` | サイクル | ファームウェアの総サンプル数。 |
| `h` | `prochot` | サイクル | 過熱信号 PROCHOT が有効だったサンプル数。 |
| `h` | `ppt` | サイクル | パッケージ電力追跡（PPT）による制限が作動したサンプル数。 |
| `h` | `socketthm` | サイクル | ソケット温度による制限が作動したサンプル数。 |
| `h` | `vrthm` | サイクル | 電圧レギュレーターの温度による制限が作動したサンプル数。 |
| `h` | `hbmthm` | サイクル | 高帯域幅メモリ（HBM）の温度による制限が作動したサンプル数。 |

### PCIe 転送とリンク {#pcie-traffic-and-link}

[転送速度の測定値](../custom-views/index.md#pcie-readings)を読み取る際は `pcie_mode` を確認してください。

- **`Sampling`** は最初の[パケット数の測定](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw)が終わるのを待っている状態です。少なくとも 1 秒待ってください。**`Counter read failed`** はドライバーから有効なカウントを取得できなかったことを示します。
- **`Estimated RX/TX`** は全パケットが最大ペイロードを使うと仮定するため、小さなパケットの転送量を過大評価する場合があります。
- **`Combined only`** はファームウェアが送受信の合計だけを返すことを示します。AI-Z は送受信の各列を空欄にし、合計の半分を転送量が多い方向の下限として使います。`est` が 0 でも、推定したリンク使用率には `~` が付きます。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `t` | `rxpci` | MiB/s | GPU の受信速度。 |
| `t` | `txpci` | MiB/s | GPU の送信速度。 |
| `t` | `pcie` | GB/s | 送受信の合計速度。 |
| `t` | `est` | 0/1 | 推定した転送速度なら 1、ファームウェアが返す合計なら 0。 |
| `l` | `gen` | — | 交渉で決まった PCIe 世代。 |
| `l` | `lanes` | — | 交渉で決まったレーン数。 |
| `l` | `replays` | 回 | PCIe の累積再送回数。 |
| `x` | `cap` | GB/s | 現在の世代とリンク幅での理論上の片方向帯域幅。 |
| `x` | `link` | % | 送受信のうち転送速度が高い方が片方向帯域幅に占める割合。 |
| `x` | `pcie_mode` | — | 転送速度の取得元、または取得できない理由。 |

### ECC エラー {#ecc-errors}

AMD SMI ではデバイス全体のエラー件数を取得できます。取得できない項目があれば、Linux では AI-Z が `ras/umc_err_count` を確認します。このファイルの集計対象はメモリコントローラーのみです。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `e` | `ecc_cor` | 件 | 訂正可能なエラー。 |
| `e` | `ecc_unc` | 件 | 訂正不能なエラー。 |
| `e` | `ecc_def` | 件 | 遅延エラー。 |

## スナップショットの詳細 {#snapshot-details}

Linux の [`ai-z --snapshot`](../cli.md#json-snapshots) は取得できない項目を省略します。項目一覧は [Linux での AMD GPU の利用](../amd-linux.md#json-export)をご覧ください。[Python 属性](../amd-linux.md#python-readings)と [ROCm ベンチマーク](../amd-linux.md#rocm-benchmarks)も解説しています。

| DMON | スナップショットの項目 | Python 属性 |
| --- | --- | --- |
| `mem` | `memory_activity` | `memory_activity_pct` |
| `vram` | `vram_util` と従来の `mem_util` | `vram_used_gib` と `vram_total_gib` から計算 |
| `gtt` | `gtt_used`（GiB） | `gtt_used_gib` |
| `samples`、`ppt` | `sample_cycles`、`ppt_cycles` | `sample_cycles`、`ppt_cycles` |
| `pcie_mode` | `pcie_status` | `pcie_status` |
