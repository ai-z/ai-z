# CLI リファレンス

Windows 11 x64 では `ai-z` で**実験段階の GUI** が開きます。Windows のターミナルでは `ai-z dmon` が GPU の測定値を出力し、`ai-z benchmark` がベンチマークを実行します。ターミナルダッシュボードとそのキー操作は Linux 向けです。

以下のダッシュボード、スナップショット、設定コマンドは Linux 向けです。

引数なしで `ai-z` を実行するとターミナル UI が開きます。**F1** でショートカットと **Params** を並べて表示します。幅が 80 桁未満なら **Tab** で一覧を切り替えます。**↑**、**↓**、**Page Up**、**Page Down** でスクロールします。

`ai-z --help` でインストール済みのビルドの引数を、`ai-z --version` でバージョンを確認します。

## ダッシュボードのコマンド {#dashboard-commands}

| コマンド | 動作 |
| --- | --- |
| `ai-z --debug` | 時系列グラフ、プロセス、推論をシミュレートします。ベンチマークは実機で動作します。 |
| `ai-z --view FILE` | 保存済みの選択を変えずに JSON レイアウトを開きます。 |
| `ai-z --check-view FILE` | レイアウトを検証して終了します。入力が無効なら終了コードはゼロ以外です。 |
| `ai-z --lang zh-CN` | 簡体字中国語を選択します。英語は `en` です。 |
| `ai-z --agent prompt` | [コーディング支援ツール](assistants.md)の設定用プロンプトを出力します。`guide`、`paths`、`schema`、`defaults` も利用できます。 |

リポジトリのルートで DMON プリセットを試します。

```sh
ai-z --check-view examples/views/dmon.json
ai-z --debug --view examples/views/dmon.json
```

## GPU の監視 {#gpu-monitoring}

`ai-z dmon` は最初にすべての GPU のインデックス、モデル名、取得できたメモリ容量を一覧表示します。計測行ではインデックスで GPU を識別します。初回はすぐに計測し、その後は **Ctrl+C** を押すまで 1 秒ごとに計測します。CSV と `noheader` では GPU の一覧を省略します。

```sh
ai-z dmon
ai-z dmon -i 0 -s pucmt -d 0.5 -c 10
ai-z dmon -o DT -s umt --csv > gpu.csv
```

`-i 0,2` で GPU のインデックス、`-d` で計測間隔（秒）、`-c` で GPU ごとの計測回数を指定します。2 番目の例では GPU 0 を 0.5 秒間隔で 10 回計測します。

`-s` で指標のグループを組み合わせます。既定は `puc` です。`-s all` ですべてのグループを表示します。

| グループ | 指標 |
| --- | --- |
| `p` | ボードの消費電力と GPU、メモリ、ホットスポットの温度 |
| `u` | GPU、メモリコントローラー（`mem`）、エンコーダー、デコーダー、ビデオ、SM、読み取り可能な Intel DRM クライアントの稼働率 |
| `c` | メモリと GPU のクロック周波数 |
| `m` | VRAM の使用量と総容量（MiB）、使用率（`vram`、パーセント） |
| `t` | PCIe の受信と送信の速度（MiB/s）、合計速度（GB/s）。`est` が 1 の場合は推定値です。 |
| `e` | 訂正可能、訂正不能、遅延の各 ECC エラー数 |
| `v` | スロットリングの状態（1 は作動中） |
| `f` | ファン速度の割合と毎分の回転数（RPM） |
| `b` | パフォーマンス状態またはポリシー、電力上限、平均と瞬時の消費電力（W）、累積消費エネルギー（mJ） |
| `r` | 電力制限、温度制限、ソフトウェアとハードウェアによる熱スロットリング、外部電源による制限の累積時間（ns） |
| `l` | PCIe の接続世代とレーン数、リセット以降の PCIe 再送回数、BAR1 の使用量と総容量（MiB） |
| `a` | JPEG とオプティカルフローエンジンの稼働率（パーセント）、ビデオクロック周波数（MHz） |
| `h` | AMD ファームウェアの総サンプル数と電力・温度制限が作動したサイクル数 |
| `x` | グラフィックス、SoC、メモリの電圧、電圧レギュレーターの温度、SoC、ファブリック、DCLK の周波数、CPU から見える VRAM と GTT、PCIe の容量、負荷、状態 |
| `i` | Intel エンジンと実行ユニット（EU）の稼働率、メモリと Xe Link の帯域幅、パッケージ電力と消費エネルギー、バーストおよびピーク電力の上限、ボードとレギュレーターの温度、スロットリングの原因 |
| `q` | Intel RAS エラー、オフラインのメモリページ数、ECC モード、デバイスの健全性。`_cor` は訂正可能、`_unc` は訂正不能を示します。メモリ ECC エラー数は `e` グループに表示されます。 |

Intel GPU では `ai-z dmon -s uciq -c 3 --csv` を試してください。AI-Z は実行時に Level Zero Sysman を読み込みます。Linux では `xe` または `i915` の sysfs と hwmon も使います。Windows では IGCL でアダプターを照合します。利用できるカウンターはドライバー、ハードウェア、権限によって異なります。初回の測定でレート計算の基準値を取得します。単発のスナップショットや Python 呼び出しでは、必要に応じて短い追加測定を行います。

Sysman のエンジンカウンターを使う場合、`engsrc` 列には `device` と表示されます。Linux でこれらのカウンターが利用できない場合、`clients` は AI-Z が `/proc` で読み取れる DRM クライアントだけを集計した値を示します。他のユーザーや短時間で終了するプロセスの負荷が含まれないことがあります。スナップショットと Python では `source` の末尾に `+fdinfo` が付きます。GPU 全体の使用率は別に測定します。`u` グループの `clients` 列には、これらのクライアントで最も稼働率が高いエンジンクラスの使用率が表示されます。

グループ `i` には空き VRAM（`free`、MiB）とカードに設定できる電力上限の最大値（`maxlim`、W）も表示されます。グループ `q` では、訂正可能なエラー数と訂正不能なエラー数が両方取得できる場合に、キャッシュと非演算部分のそれぞれの合計（`cache_tot`、`noncomp_tot`）を表示します。

`memrd` と `memwr` の単位は十進の MB/s です。`membw` は両者の合計をピーク帯域幅で割った値です。ドライバーがピーク値を返さない場合は表示されません。`vram` は容量の使用率です。`xerx` と `xetx` は測定できた Xe Link ポートの合計です。`pkgpwr` と `pkgmj` は GPU パッケージの値です。カード全体の電力や消費エネルギーとは区別してください。`reason` には `PL1+thermal` など複数のクロック制限要因が表示されます。

Linux で Level Zero を使って実行ユニットを測定するには、**F4 → Sampling → Intel EU profiling** を開き、**Space** で有効にして **S** で保存し、AI-Z を再起動します。`config.ini` で `intelEuProfiling=true` と設定することもできます。既定では無効で、ダッシュボード、`dmon` のグループ `i`、スナップショットに適用されます。

起動時に `ZET_ENABLE_METRICS=0` または `ZET_ENABLE_METRICS=1` を明示すると、保存した設定より優先されます。ドライバーが時間ベースの対応メトリックグループを公開し、GPU パフォーマンスカウンターへのアクセスを許可している必要があります。他のプロファイラーがカウンターを使用中の場合もあります。一度だけ試す手順は [Linux の Xe ドライバーの権限](gpus/intel.md#linux-xe-permissions)をご覧ください。

`euact`、`eustall`、`euidle` は、実行ユニットの稼働、ストール、アイドルの時間割合を示します。AI-Z は EU または XVE カウンターを直接読み取ります。稼働とストールの割合のみ取得できる場合、100% からその合計を引いてアイドルの割合を求めます。初回の測定でストリームを開きます。`ai-z dmon` コマンドは取得できない値を `-` と表示します。

Linux で AMD GPU を使う場合は `ai-z dmon -s ubalhx -c 2 --csv` を試してください。`pstate` 列には `auto` などのポリシーが表示されることがあります。グループ `h` と `x` の単位と意味は [AMD メトリック一覧](gpus/amd.md#amd-metric-reference)を参照してください。値を取得できない場合は[ドライバーとセンサーへのアクセス権](gpus/amd.md#enable-more-readings)を確認してください。

Windows では ADLX 対応ビルドで AMD のファン回転数（RPM）、電圧、ホットスポット温度、メモリ温度を取得できます。ドライバーがボード全体の消費電力を返す場合、メモリの消費電力も含まれます。

対応する NVIDIA GPU では `ai-z dmon -s brlafv -c 2 --csv` でこれらの値とファン速度、現在のスロットリング状態を取得できます。同じ GPU の連続する `energy` の差を 1000 で割ると、その間の消費エネルギー（ジュール）が得られます。カウンターがリセットされた区間は除外してください。`thermal` の時間は `swtherm` や `hwtherm` と重なる場合があるため、合算しないでください。各列の単位は [NVIDIA メトリック一覧](gpus/nvidia.md#nvidia-metric-reference)を参照してください。`sm` が欠測のままなら [SM 稼働率の測定設定](gpus/nvidia.md#enable-sm-activity)を確認してください。

ハイフン（`-`）は値を取得できないことを示します。一部の速度の算出には 2 回の計測が必要です。`-o D` で現地の日付、`-o T` で現地の時刻、`-o DT` で両方を表示します。CSV の列名には単位が付きます。`--format csv,nounit` で単位を省略し、`--format csv,noheader` でデータ行のみを出力できます。すべてのオプションは `ai-z dmon --help` で確認できます。

## JSON スナップショット {#json-snapshots}

ダッシュボードを開かずに 1 回分の測定値をファイルに書き込みます。

```sh
ai-z --snapshot > snapshot.json
```

JSON オブジェクトには UTC の `timestamp` と `devices` 配列が含まれます。`device_type` で項目を選びます。測定値には単位が付き、フィールドの欠落は取得不能を示します。GPU の `vram_util` と旧フィールド `mem_util` は VRAM 占有率、`memory_activity` はメモリコントローラーの稼働率です。

最初のスナップショットを出力する前に、AI-Z は短い間隔で CPU、ディスク、ネットワークの変化を測定します。有効な差分が得られないときは値を省略します。ディスク、ネットワーク、PCIe の方向別速度の単位は MiB/s（毎秒 1,048,576 バイト）です。旧版の MB/s 表記から変わりましたが、数値とフィールド名は同じです。

対応 GPU では `energy` の単位は mJ、`power_cap_time` などのスロットリング時間は ns、`bar1_used` と `bar1_total` はバイトです。

Intel のスナップショットにはエンジン別の `engine_*` 稼働率、ポート別の `xe_link_port_*` レート（MB/s）、`ras_*` の整数カウントが含まれます。`memory_bandwidth_util` は帯域幅の使用率です。

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

`ai-z --snapshot --snapshot-loop 1000` または `ai-z --snapshot --snapshot-loop=1000` で、**Ctrl+C** を押すまで毎秒測定します。既定の間隔は 500 ms、最小値は 10 ms です。端末では同じ画面を更新します。リダイレクトすると 1 行に 1 個の JSON オブジェクトが出力されるので、`ai-z --snapshot --snapshot-loop 1000 > samples.jsonl` でログを保存できます。

## レポート {#reports}

- `ai-z --hardware` はハードウェアレポートを出力して終了します。
- `ai-z benchmark` は利用可能なすべての[ベンチマーク](benchmarks.md#run-the-suite)を実行し、結果の表を出力して終了します。
- `ai-z --bench-report` は[ベンチマーク一式](benchmarks.md)を実行し、HTML の保存先を表示します。既存の結果だけを出力するには Benchmarks で **2** を押します。

## Windows の診断 {#windows-diagnostics}

`ai-z dmon -s uciq -c 3` で GPU の測定値を確認できます。Windows 11 の実験段階の GUI では「Hardware」にデバイスとドライバーの情報が表示されます。

## 構成ファイル {#configuration-files}

`ai-z --agent paths` で使用中の設定とビューの場所を確認します。Linux の既定は `~/.config/ai-z/`、XDG 設定時は `$XDG_CONFIG_HOME/ai-z/` です。設定は `config.ini`、インポートしたレイアウトは `views/` にあります。外部で編集したら AI-Z を再起動します。
