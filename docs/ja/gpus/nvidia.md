# NVIDIA GPU

ワークロードの実行中に、DMON で GPU の稼働率、VRAM 使用量、消費電力、クロック制限を比較できます。AI-Z はインストール済みのドライバーから NVIDIA Management Library（NVML）を読み込みます。

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s pucmt -c 5 -d 1
```

最初のコマンドで GPU 番号を一覧表示します。次のコマンドの `0` を対象の NVIDIA GPU の番号に置き換えると、1 秒間隔で 5 回測定できます。ハイフン（`-`）は欠測を表し、ゼロは有効な測定値です。各グループと単位は[メトリック一覧](#nvidia-metric-reference)を参照してください。

## 稼働率とメモリの比較 {#compare-utilization-and-memory}

- **GPU はどの程度稼働しているか。** `util` はカーネルが実行されていた時間の割合、`sm` は稼働中のストリーミングマルチプロセッサ（SM）の割合です。小さなカーネルでは `util` が高くても多くの SM が待機している場合があります。
- **モデルはデータを転送しているか。** リクエストの合間には、モデルがメモリを確保したまま `vram` が高い状態で `mem` がゼロ近くまで下がることがあります。PCIe 転送は `rxpci` と `txpci` で確認します。Linux のダッシュボードでは **F5** で [GPU プロセス](../processes.md)を確認できます。

## 電力とクロック制限の確認 {#check-power-and-clock-limits}

```sh
ai-z dmon -i 0 -s pcbrvfla -c 5 -d 1 --csv
```

`pclk` が低下したら、`pwr` と `limit` を比較し、`gtemp` と `throt` を確認します。短いクロック低下は次の測定までに解消することがあります。グループ `r` は制限が働いた累積時間をナノ秒で記録します。1 秒間に `pwrcap` が 250,000,000 増えた場合、電力制限が 250 ミリ秒働いたことになります。温度関連のカウンターには重複があるため合計できません。

`avgpwr` と `instpwr` を比較すると、消費電力の瞬間的な上昇を確認できます。同じ GPU で連続して測定した `energy` の差を 1000 で割ると、消費エネルギー（J）が求まります。カウンターがリセットされた区間は除外します。

## SM 稼働率の測定を有効にする {#enable-sm-activity}

グループ `u` を選ぶと AI-Z は自動的に `sm` を要求します。通常のユーザーアカウントで次のコマンドを実行し、**2 回目と 3 回目の測定値**を確認します。

```sh
ai-z dmon -i 0 -s u -c 3 -d 0.5 --csv
```

初回の測定で基準値を取得します。[NVML GPU Performance Monitoring（GPM）](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmFunctions.html) には、100 ミリ秒を超える間隔で取得した 2 回分の有効なサンプルが必要です。`sm` にゼロを含む数値が表示されれば、すでにアクセスできています。AI-Z が GPM に要求するのはこの項目だけです。

### GPM ストリームの確認 {#check-the-gpm-stream}

`sm` が欠測のままなら、まず GPU とドライバーを確認します。NVIDIA の資料では、GPM の対象は Hopper 以降の対応 GPU です。多くの GeForce カードでは `util` を取得できても SM 稼働率を個別に取得できません。

[`nvidia-smi`](https://docs.nvidia.com/deploy/nvidia-smi/) には NVIDIA 側の番号を指定します。番号が異なる場合は、最初のコマンドが出力する PCI アドレスと[ハードウェア](../hardware.md#gpu-specifications)画面（Linux のダッシュボードでは **F2**）のアドレスを照合してください。

```sh
nvidia-smi --query-gpu=index,pci.bus_id,name,driver_version --format=csv
nvidia-smi gpm -i 0 -g
```

ストリームを操作できるのは、対応する Linux 環境と TCC モードの Windows 環境です。ドライバーが **No GPM capable devices found** と表示した場合は権限を変更しないでください。コマンドを認識しない場合、そのバージョンのツールではこの方法で確認できません。

ストリームが**無効**なら、管理者が `nvidia-smi gpm -i 0 -s 1` で対象 GPU のストリームを有効にできます。`-g` で状態を再確認し、通常のユーザーアカウントで再度 3 回測定します。元の無効な状態に戻すには、管理者として `nvidia-smi gpm -i 0 -s 0` を実行します。

Linux では、AI-Z の `sm` を次のコマンドの **smutil** 列（GPM メトリック 2）と比較します。NVIDIA のツールの通常の **sm** 列は GPU の稼働時間の割合です。このコマンドは [SM 占有率（3）、Tensor Core 稼働率（5）、DRAM 帯域使用率（10）](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html)も要求します。AI-Z はこの 3 項目を表示しません。

```sh
nvidia-smi dmon -i 0 --gpm-metrics 2,3,5,10 -c 3
```

### Linux のカウンター権限 {#linux-counter-permissions}

[NVIDIA のプロファイリング権限](https://developer.nvidia.com/ERR_NVGPUCTRPERM)は、GPM ストリームとは別に、制限付きパフォーマンスカウンターへのアクセスを管理します。ハイフンだけでは権限不足と判断できません。対応 GPU では、管理者がロード済みドライバーの設定を調べ、システムにインストールされた信頼できる AI-Z で 1 回測定し、一般ユーザーの結果と比較できます。

```sh
grep RmProfilingAdminOnly /proc/driver/nvidia/params
sudo ai-z dmon -i 0 -s u -c 3 -d 0.5 --csv
```

管理者でも同じ項目が欠測する場合は設定を変更しないでください。値が `0` なら全ユーザーにプロファイリングが許可されています。`1` の場合、既定では特権ユーザーだけがプロファイリングできます。単発の測定なら制限を維持します。権限を広げると、他のユーザーの GPU 活動が見えるようになる可能性があります。

- **共有ホストの場合。** R610 以降では、管理者が特定のアカウントに `profiler-device` の読み取り権限を付与できます。[NVIDIA のユーザー別設定手順](https://developer.nvidia.com/ERR_NVGPUCTRPERM)に従ってデバイスノードを特定し、権限を付与します。
- **専用マシンの場合。** 管理者権限でのテストで権限不足と確認でき、すべてのローカルユーザーを信頼できる場合は、管理者が `/etc/modprobe.d/nvidia-profiling.conf` に次の設定を記述できます。すでに設定があれば重複を避けるため、既存の値を変更します。

```ini
options nvidia NVreg_RestrictProfilingToAdminUsers=0
```

初期 RAM ディスクからドライバーを読み込む場合は、Debian や Ubuntu では `sudo update-initramfs -u -k all`、Red Hat 系では `sudo dracut --regenerate-all -f` で再構築します。再起動後、実際に読み込まれた値を確認し、一般ユーザーで再度測定します。制限を戻すには、値を `1` に設定し、必要に応じて再構築してから再起動します。

### Windows のカウンター権限 {#windows-counter-permissions}

NVIDIA のツールで `ERR_NVGPUCTRPERM` が表示された場合は、**管理者として実行**でターミナルを開き、先ほどの 3 回分の測定コマンドを再実行します。結果が変わらなければ現在の権限を維持します。すべてのユーザーを信頼できる専用マシンでは、管理者が[ドライバー設定](https://developer.nvidia.com/ERR_NVGPUCTRPERM)を変更できます。

- **NVIDIA App 11.0.6 以降。** **システム → 詳細設定 → 開発者 → GPU パフォーマンス カウンターの管理**を開き、すべてのユーザーにアクセスを許可します。
- **NVIDIA コントロール パネル**がある場合は、**デスクトップ**で**開発者設定を有効にする**にチェックを入れます。**開発者 → GPU パフォーマンス カウンターの管理**を開き、すべてのユーザーにアクセスを許可して**適用**を選びます。

通常のターミナルで再度測定します。制限を戻すには、管理者のみに許可する設定を再び選びます。これらの設定を変更しても、GPM 非対応の GPU では GPM を利用できません。

## NVIDIA メトリック一覧 {#nvidia-metric-reference}

グループの文字を組み合わせて [`ai-z dmon -s`](../cli.md#gpu-monitoring) に指定します。以下は AI-Z が NVML から取得するか、その測定値から計算できる列です。`-s all` には他社向けの項目も含まれます。AI-Z の NVIDIA コレクターでは、`mtemp`、`hot`、`vid`、ECC カウンターは空欄のままです。

Linux のダッシュボードでは **3** で DMON を開き、**Tab** で GPU を選択し、**V** で表示する列を選びます。表示対象の GPU から値を取得するまで、その列は非表示となり、スイッチはグレーになります。

### GPU とメディアエンジン {#gpu-and-media-engines}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `u` | `util` | % | 1 つ以上の GPU カーネルが実行されていた時間の割合。 |
| `u` | `sm` | % | 稼働していたストリーミングマルチプロセッサの平均割合。GPM が必要です。 |
| `u` | `enc` | % | 動画エンコーダーの稼働率。 |
| `u` | `dec` | % | 動画デコーダーの稼働率。 |
| `a` | `jpeg` | % | JPEG エンジンの稼働率。 |
| `a` | `ofa` | % | オプティカルフローアクセラレーターの稼働率。 |

### メモリと BAR1 {#memory-and-bar1}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `u` | `mem` | % | GPU メモリを読み書きしていた時間の割合。 |
| `m` | `used` | MiB | 使用中の VRAM 容量。 |
| `m` | `total` | MiB | ドライバーが報告する VRAM 総容量。 |
| `m` | `vram` | % | VRAM 総容量に対する使用量の割合。 |
| `i` | `free` | MiB | VRAM 総容量から使用量を引いた空き容量。NVIDIA GPU でも AI-Z が計算します。 |
| `l` | `bar1` | MiB | CPU や他のデバイスから VRAM にアクセスできるようにマッピングする BAR1 領域の使用量。 |
| `l` | `bar1total` | MiB | BAR1 領域の総容量。 |

### クロックと冷却 {#clocks-and-cooling}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | 現在のグラフィックスクロック。 |
| `c` | `mclk` | MHz | 現在のメモリクロック。 |
| `a` | `vclk` | MHz | 現在の動画エンジンのクロック。 |
| `b` | `pstate` | — | 現在のパフォーマンス状態。P0 が最高性能です。 |
| `p` | `gtemp` | °C | GPU 温度。 |
| `f` | `fan` | % | ドライバーが要求するファンの目標回転速度の割合。 |
| `f` | `rpm` | RPM | 先頭のファンの実測回転数。 |

### 電力とエネルギー {#power-and-energy}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `p` | `pwr` | W | 主な電力測定値。平均化の方法は GPU によって異なります。 |
| `b` | `limit` | W | 現在の GPU 電力上限。 |
| `b` | `avgpwr` | W | ドライバーの測定期間内の平均電力。 |
| `b` | `instpwr` | W | 瞬時電力。 |
| `b` | `energy` | mJ | デバイスの累積消費エネルギー。 |

### クロック制限 {#clock-limits}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `v` | `throt` | 0/1 | 電力制限、温度制限、ハードウェアによる減速、電力ブレーキのいずれかが有効かどうか。アイドルだけならゼロです。 |
| `r` | `pwrcap` | ns | 電力上限による制限が働いた累積時間。 |
| `r` | `thermal` | ns | 温度制御ポリシーによる制限が働いた累積時間。 |
| `r` | `swtherm` | ns | 高温のためソフトウェアがクロックを下げた累積時間。 |
| `r` | `hwtherm` | ns | 高温のためハードウェアがクロックを下げた累積時間。 |
| `r` | `hwbrake` | ns | 電源ユニットなどからの外部電力ブレーキ信号が有効だった累積時間。 |

### PCIe 転送とリンク {#pcie-traffic-and-link}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `t` | `rxpci` | MiB/s | GPU の受信速度。 |
| `t` | `txpci` | MiB/s | GPU の送信速度。 |
| `t` | `pcie` | GB/s | 送受信の合計速度。 |
| `t` | `est` | 0/1 | 推定値かどうか。NVML から直接取得した速度ならゼロです。 |
| `l` | `gen` | — | 交渉で決まった PCIe 世代。 |
| `l` | `lanes` | — | 交渉で決まったレーン数。 |
| `l` | `replays` | 回 | リセット以降の PCIe 累積再送回数。 |
| `x` | `cap` | GB/s | 現在の世代とリンク幅での理論上の片方向帯域幅。 |
| `x` | `link` | % | 送受信のうち転送速度が高い方が片方向帯域幅に占める割合。 |
| `x` | `pcie_mode` | — | カウンターの状態。`RX/TX` は送受信の両方を取得できることを表します。 |

## スナップショットの詳細 {#snapshot-details}

Linux では [`ai-z --snapshot`](../cli.md#json-snapshots) で 1 回分の測定値を取得できます。`source` が `nvml` であることを確認します。取得できない項目は省略されます。`sm` は連続した測定が必要なため、DMON で確認してください。[Python API](../python-api.md#gputelemetry) では測定値を数値として取得できます。

| DMON | スナップショットの項目 | Python 属性 |
| --- | --- | --- |
| `mem` | `memory_activity` | `memory_activity_pct` |
| `vram` | `vram_util` と従来の `mem_util` | `vram_used_gib` と `vram_total_gib` から計算 |
| `bar1`、`bar1total` | `bar1_used`、`bar1_total`（バイト） | `bar1_used_bytes`、`bar1_total_bytes` |
| `energy` | `energy`（mJ） | `energy_mj` |
| `pwrcap` | `power_cap_time`（ns） | `power_cap_ns` |
