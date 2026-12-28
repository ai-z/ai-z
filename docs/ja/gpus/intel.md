# Intel GPU

DMON ではエンジンの稼働率、メモリ帯域幅、消費電力、エラーを確認できます。AI-Z は Intel ドライバーから直接値を取得するため、`xpu-smi` のインストールは不要です。

```sh
ai-z dmon -c 1
ai-z dmon -i 0 -s uciq -c 3 -d 0.5 --csv
```

最初のコマンドで GPU 番号を確認し、`0` を Intel GPU の番号に置き換えます。次のコマンドで稼働率、クロック、Intel のカウンター、ハードウェアエラーを 3 回測定します。転送速度の算出には 2 回の測定が必要です。ハイフンは欠測を表し、ゼロは有効な測定値です。

Linux で Intel GPU 全体の使用率を取得できない場合、概要とタイムラインのグラフには **Clients** と表示されます。この値は、AI-Z が読み取れる GPU クライアントのうち、最も稼働率が高いエンジンクラスの使用率です。他のセッションや短時間で終了するクライアントの処理が集計から漏れる場合があります。`ai-z dmon -s uiv -c 3` を実行すると、クライアントと各エンジンの使用率、クロック制限の状態を一緒に確認できます。

## EU プロファイリングの有効化 {#enable-eu-profiling}

Linux で実行ユニット（EU）の稼働、ストール、アイドル時間の割合を調べるには、**F4 → Sampling → Intel EU profiling** を開いて **Space** で有効にし、**S** で保存して AI-Z を再起動します。[config.ini](../cli.md#configuration-files) に `intelEuProfiling=true` が設定されます。既定では無効です。`ZET_ENABLE_METRICS=1` または `ZET_ENABLE_METRICS=0` を明示すると、そのプロセスでは環境変数が保存済みの設定より優先されます。

Windows では PowerShell で `$env:ZET_ENABLE_METRICS = "1"` を設定し、同じセッションで `ai-z dmon -s i -c 3 -d 0.5 --csv` を実行します。

Linux では次のコマンドで 1 回だけ有効にできます。

```sh
ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
```

対象の GPU の 2 回目と 3 回目の `euact`、`eustall`、`euidle` を確認します。初回は Level Zero のストリームを開きます。新しい GPU では `XVE_ACTIVE` と `XVE_STALL` を読み取ります。ドライバーがアイドル時間を返さない場合は、100% から稼働とストールの割合を引いて求めます。

### Linux の Xe ドライバーの権限 {#linux-xe-permissions}

プロファイリングを有効にすると、AI-Z がドライバーにカウンターを要求します。ストリームを開く権限は Linux が管理します。まず [Xe ドライバーの設定](https://dgpu-docs.intel.com/configuration-and-optimization/profiling/pytorch-profiler/scope-profiler.html#requirements)を確認してください。

```sh
sysctl dev.xe.observation_paranoid
```

すでに `0` の場合は変更せず、上のコマンドを一般ユーザーで試してください。

**アクセス制限を維持する場合。** [`dev.xe.observation_paranoid=1`](https://codebrowser.dev/linux/linux/drivers/gpu/drm/xe/xe_oa.c.html#2063) の場合、GPU が EU ストールの測定に対応していても一般ユーザーはアクセスを拒否されることがあります。管理者は設定を `1` のままにして、システムにインストールされた信頼できる AI-Z で短時間の測定を実行できます。次のコマンドはこの実行時だけプロファイリングを有効にします。

```sh
sudo env ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
```

**一般ユーザーに一時的に許可する場合。** 専用マシンでは管理者が値を `1` から `0` に変更できます。デバイスにアクセスできるプロセスから他のユーザーの GPU 活動も見えるようになります。共有ホストでは事前に管理者の承認を得てください。測定は一般ユーザーで行い、失敗した場合も直後に `1` に戻してください。

```sh
sudo sysctl -w dev.xe.observation_paranoid=0
ZET_ENABLE_METRICS=1 ai-z dmon -s i -c 3 -d 0.5 --csv
sudo sysctl -w dev.xe.observation_paranoid=1
```

Linux でメトリックグループが見つからない場合は [Intel のメトリックライブラリ](https://dgpu-docs.intel.com/configuration-and-optimization/profiling/pytorch-profiler/scope-profiler.html#requirements)を確認します。ディストリビューションによっては `intel-metrics-discovery` と `intel-metrics-library` として提供されています。

Xe の権限設定がない場合はドライバーを確認します。旧来の `i915` ドライバーには[別の権限設定](https://github.com/intel/opencl-intercept-layer/blob/main/docs/mdapi.md)があります。Windows では Windows のドライバーが権限を管理します。3 項目とも欠測が続く場合は、Intel Level Zero ランタイムが時間ベースの EU または XVE メトリックグループを提供しているか確認し、他の GPU プロファイラーを閉じて AI-Z を再起動します。

## Windows での測定値 {#windows-readings}

Intel Arc と Iris GPU では、AI-Z は Intel Graphics Control Library（IGCL）を使って Level Zero で取得できない値を補います。ドライバーに応じて、GPU 使用率、GPU とメモリのクロックと温度、ファン回転数、消費電力、スロットリングの原因を確認できます。消費電力、温度、メモリクロックが取得できない場合は Windows D3DKMT も利用します。

`PCIE:--` と表示される場合は、Intel グラフィックスドライバーを更新し、`ai-z dmon -s l -c 3` で `gen` と `lanes` を確認してください。一部の環境では IGCL の `ctlPciGetState()` が[エラー `0x40000019`](https://github.com/intel/drivers.gpu.control-library/issues/115) を返します。AI-Z は続いて Windows SetupAPI を試しますが、リンク速度と幅を取得できないことがあります。

## Intel メトリック一覧 {#intel-metric-reference}

以下は AI-Z が Intel GPU から取得できる DMON の列です。グループの文字を [`ai-z dmon -s`](../cli.md#gpu-monitoring) に指定します。`-s all` には他社向けの列も含まれます。取得できる値は GPU、ドライバー、権限によって異なります。プロファイリングの有効化が必要なのは EU の 3 項目だけです。

**3** で DMON を開き、**V** で列を設定します。表示対象の GPU から値を取得するまで列は非表示となり、スイッチはグレーになります。複数の GPU がある場合は **Tab** で 1 台を選択できます。一度取得すれば、その後の欠測時も切り替えられます。

### エンジンと実行ユニット {#engines-and-execution-units}

各エンジンは同時に動くため、割合は合計できません。AI-Z はエンジンの種類ごとに最も高い稼働率を表示します。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `u` | `util` | % | GPU 全体の稼働率。全体の値がない場合は最も忙しいエンジンの値を使うことがあります。 |
| `u` | `clients` | % | 読み取り可能な Intel DRM クライアントのうち、最も稼働率が高いエンジンクラスの使用率 |
| `i` | `compute` | % | 演算エンジンの稼働率。 |
| `i` | `render` | % | レンダリングエンジンの稼働率。 |
| `i` | `copy` | % | データ転送に使うコピーエンジンの稼働率。 |
| `i` | `3d` | % | 3D エンジンの稼働率。 |
| `u` | `enc` | % | 動画エンコーダーの稼働率。 |
| `u` | `dec` | % | 動画デコーダーの稼働率。 |
| `u` | `vid` | % | ドライバーが返すメディアまたはコーデックの総合稼働率。 |
| `i` | `enhance` | % | 映像の後処理などを行うメディア拡張エンジンの稼働率。 |
| `i` | `engsrc` | — | `device` はデバイスのカウンター、`clients` は読み取れる Linux DRM クライアントのみ。 |
| `i` | `euact` | % | EU が命令を実行していた時間の割合。 |
| `i` | `eustall` | % | データ待ちなどで EU に仕事があっても命令を発行できなかった時間の割合。 |
| `i` | `euidle` | % | EU に実行する仕事がなかった時間の割合。 |

### メモリと帯域幅 {#memory-and-bandwidth}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `m` | `used` | MiB | 使用中のデバイスメモリ。 |
| `m` | `total` | MiB | ドライバーが報告するメモリ総容量。 |
| `i` | `free` | MiB | 総容量から使用量を引いた空き容量。 |
| `m` | `vram` | % | メモリ総容量に対する使用量の割合。 |
| `i` | `memrd` | MB/s | GPU メモリからの毎秒の読み出し量。 |
| `i` | `memwr` | MB/s | GPU メモリへの毎秒の書き込み量。 |
| `i` | `membw` | % | 読み書きの合計速度をピーク帯域幅で割った値。ピーク値が必要です。 |

### クロックと冷却 {#clocks-and-cooling}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `c` | `pclk` | MHz | 現在の GPU コアクロック。 |
| `c` | `mclk` | MHz | 現在のメモリクロック。 |
| `a` | `vclk` | MHz | 現在のメディアエンジンのクロック。 |
| `p` | `gtemp` | °C | GPU 温度。取得できない場合は全体の温度センサーを使用します。 |
| `p` | `mtemp` | °C | GPU メモリ温度。 |
| `i` | `board` | °C | 基板温度。 |
| `i` | `vrtemp` | °C | 電圧レギュレーター温度。 |
| `f` | `rpm` | RPM | 報告されたファン回転数の最大値。 |
| `f` | `fan` | % | ドライバーが返すファン速度の最大値（百分率）。 |
| `v` | `throt` | 0/1 | GPU クロックが制限されているかどうか。 |
| `i` | `reason` | — | 電力や温度など、現在の制限要因。複数の場合があります。 |

### 電力と電力量 {#power-and-energy}

カード全体の値には GPU パッケージ分が含まれることがあるため、足し合わせると二重計上になる場合があります。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `p` | `pwr` | W | 主な消費電力の値。取得できればカード全体の平均電力を使います。 |
| `b` | `avgpwr` | W | 測定区間でのカード全体の平均電力。 |
| `b` | `instpwr` | W | カード全体の瞬時電力。 |
| `b` | `energy` | mJ | カード全体の累積電力量。連続する値の差が区間の消費量です。 |
| `i` | `pkgpwr` | W | GPU パッケージの平均電力。 |
| `i` | `pkgmj` | mJ | GPU パッケージの累積電力量。 |
| `b` | `limit` | W | 設定されたカードの電力上限。取得できない場合は短時間の上限を使うことがあります。 |
| `i` | `burst` | W | 短時間の電力上限。 |
| `i` | `peak` | W | ピーク電力の上限。 |
| `i` | `maxlim` | W | カードに設定できる電力上限の最大値。 |
| `x` | `volt` | mV | GPU コア電圧。 |
| `x` | `memvolt` | mV | メモリ電圧。 |

### PCIe と Xe Link {#pcie-and-xe-link}

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `l` | `gen` | — | 現在の PCIe 世代。 |
| `l` | `lanes` | — | 現在の PCIe レーン数。 |
| `l` | `replays` | 件 | PCIe の累積再送回数。 |
| `t` | `rxpci` | MiB/s | GPU が PCIe で受信する速度。 |
| `t` | `txpci` | MiB/s | GPU が PCIe で送信する速度。 |
| `t` | `pcie` | GB/s | PCIe の送受信速度の合計。 |
| `t` | `est` | 0/1 | PCIe 転送量が推定値かどうか。Intel の直接測定ではゼロです。 |
| `x` | `cap` | GB/s | 現在のリンクの理論上の片方向帯域幅。 |
| `x` | `link` | % | PCIe の転送量が多い方向の速度が片方向帯域幅に占める割合。 |
| `x` | `pcie_mode` | — | 権限エラーなど、PCIe カウンターの状態。 |
| `i` | `xerx` | MB/s | 測定できた Xe Link ポートの受信速度の合計。 |
| `i` | `xetx` | MB/s | 測定できた Xe Link ポートの送信速度の合計。 |

### エラーと健全性 {#errors-and-health}

各 [Level Zero エラー分類](https://github.com/oneapi-src/level-zero/blob/master/include/zes_api.h#L7979-L8001)では `_cor` が訂正可能なエラー、`_unc` が訂正不能なエラーの累積件数です。同じ GPU の連続する値を比較し、カウンターがリセットされた区間は除外します。

| グループ | DMON | 単位 | 意味 |
| --- | --- | --- | --- |
| `q` | `health` | — | 正常から故障まで、ドライバーによるデバイスの状態判定。 |
| `q` | `ecc_on` | 0/1 | メモリの誤り訂正（ECC）が有効かどうか。 |
| `q` | `offline` | ページ | 使用対象から外されたメモリページ数。 |
| `e` | `ecc_cor`、`ecc_unc` | 件 | メモリエラー。 |
| `q` | `reset_cor`、`reset_unc` | 件 | ドライバーがエンジンのリセットを試みた回数。 |
| `q` | `prog_cor`、`prog_unc` | 件 | GPU が報告したプログラミングエラー。 |
| `q` | `drv_cor`、`drv_unc` | 件 | 低レベルドライバーの通信エラー。 |
| `q` | `comp_cor`、`comp_unc` | 件 | 演算ハードウェアのエラー。 |
| `q` | `noncomp_cor`、`noncomp_unc` | 件 | 固定機能ハードウェアのエラー。 |
| `q` | `noncomp_tot` | 件 | 非演算エラーの両方の値が得られた場合の合計。 |
| `q` | `cache_cor`、`cache_unc` | 件 | キャッシュエラー。 |
| `q` | `cache_tot` | 件 | キャッシュエラーの両方の値が得られた場合の合計。 |
| `q` | `disp_cor`、`disp_unc` | 件 | 表示系のエラー。 |
| `q` | `scale_cor`、`scale_unc` | 件 | Scale Fabric の相互接続エラー。 |
| `q` | `l3fab_cor`、`l3fab_unc` | 件 | L3 キャッシュの相互接続エラー。 |
| `q` | `pcie_cor`、`pcie_unc` | 件 | PCIe エラー。 |
| `q` | `fabric_cor`、`fabric_unc` | 件 | SoC 内の相互接続エラー。 |
| `q` | `soc_cor`、`soc_unc` | 件 | SoC 内部のエラー。 |

## スナップショットの詳細 {#snapshot-details}

`ai-z --snapshot` でエンジン別、ポート別、エラー分類別の値を確認できます。欠測項目は省略されます。[Python API](../python-api.md) では `engine_util_pct`、`xe_link_mbps`、`ras_errors` に同じ内訳が入ります。

| スナップショットの項目 | 意味 |
| --- | --- |
| `client_busy` | 読み取り可能な Intel DRM クライアントのうち、最も稼働率が高いエンジンクラスの使用率（%） |
| `engine_*` | 個々のエンジンまたはエンジングループの稼働率（%）。タイルとエンジンの番号で識別します。 |
| `xe_link_port_*_rx`、`xe_link_port_*_tx` | Xe Link ポートごとの受信速度と送信速度（MB/s）。 |
| `ras_*` | 信頼性、可用性、保守性に関わるエラーの分類別、重大度別の件数。 |
| `source` | 取得元。末尾の `+fdinfo` はエンジンの内訳が Linux のクライアントカウンターに由来することを示します。 |

AI-Z は実行時に Level Zero Sysman を読み込みます。Linux では sysfs と hwmon から不足分を補います。仕様は[ハードウェア](../hardware.md#gpu-specifications)、ダッシュボードのメトリック ID は[カスタムビュー](../custom-views/index.md#gpu-board-sensors)を参照してください。
