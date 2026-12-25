# カスタムビュー

AI-Z は **System Overview** で起動します。`1` で概要に戻り、`2` で Timelines、`3` で H. Bars、`4` で Custom を開きます。`--view` で指定したファイルは直接開きます。

## 1 基の GPU を追跡する {#follow-one-gpu}

複数 GPU 環境では `Tab` で **All GPUs** から各デバイスを順に選び、**All GPUs** に戻ります。この選択はセッション中、内蔵の 3 ビューと **Processes** で共通です。選択欄は GPU が 2 基以上あるときだけ表示されます。カスタム JSON は独自のデバイス指定を維持します。

| ビュー | GPU 選択時の変化 |
| --- | --- |
| `1` System Overview | 該当行に印が付きます。各デバイスの負荷、使用中と空きの VRAM、消費電力、温度を比較できます。 |
| `2` Timelines | GPU グラフは選んだデバイスのサンプルを使います。ホスト指標とモデルサーバーは独立したままです。 |
| `3` H. Bars | **All GPUs** で各 GPU の棒グラフを比較するか、1 基を選んで絞り込みます。1 基なら自動で展開します。 |
| `F5` Processes | 対象 GPU のプロセスに絞り込みます。`G` で選択を解除すると CPU プロセスも含まれます。 |

**All GPUs** の **Total PCIe** は方向別の転送量を報告する GPU だけを合計します。RX+TX の合算値は別の行、システム全体の値は **System PCIe** と表示されます。

## 変化を詳しく調べる {#inspect-a-change}

**Timelines** は **Activity** で開きます。GPU ごとに左側の **Usage** と **SM** から右にたどると履歴が見えます。どちらも 0～100% で、最新のサンプルは右端です。短い線で値とグラフを結びます。デバイス間は実線、同じデバイスのグラフ間は破線で区切ります。狭い場合は下線でグラフの高さを確保します。

左列に各 GPU の現在の PCIe 世代とレーン数が出ます。**RX** は GPU の受信、**TX** は送信、チルダ（～）は推定値です。合算値しか得られない場合は **RX+TX** と表示します。一時停止してカーソルを動かすとその時点のリンクと転送量を確認できます。余裕があれば VRAM、温度、消費電力、クロックも表示します。

**Usage** は GPU の使用率です。[SM 使用率](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html)を取得できる NVIDIA GPU では **SM** が稼働中のストリーミングマルチプロセッサの割合を示します。SM はシェーダーコアの集まりで、一部しか使わなくても GPU 使用率は高くなります。取得できない場合は **SM N/A** を表示し、使用率グラフが高さ全体を使います。

**CPU** 欄の **Usage** と **Hottest Core** は同じグラフを使います。通常色は全体の使用率、赤は最も忙しい論理 CPU までの差です。全体 25%、最大 80% なら 25～80% が赤くなります。境界は端末の行に丸められます。停止してカーソルを動かすと両方の数値と、下の **RAM** 行で同時点のメモリ使用量と総容量を読めます。余裕があれば **Avg** と **Peak** に CPU 全体の統計が出ます。

**Activity** では GPU が上半分、**CPU** と **I/O** が下半分を分け合います。80×24 で GPU が 1 基なら順に 10、5、5 行です。複数の場合はグラフに必要な高さを確保し、4 基展開すると最初のページが埋まります。`Page Down` で CPU、I/O、追加のモデルサーバーを表示します。

**I/O** は上が **Disk Read**、下が **Disk Write** で共通の目盛りです。点はゼロ、空白は欠損です。ネットワーク履歴は `V` で **Net RX** と **Net TX** を有効にして `S` で保存します。**Activity** で `T` を 1 回押すと **Saved** に戻ります。

`3` で **H. Bars** に移ると同じ枠で現在値を確認できます。棒は共通の百分率目盛りを使い、速度、温度、クロックの右端の値は **Scale** に出ます。点線だけならゼロ、欠損時は棒がなく **N/A** と表示します。Timelines を停止しても H. Bars は更新を続けます。

**Activity** ではデータと表示領域があれば GPU 欄にメモリコントローラー（**MCtrl**）、エンコーダー（**Enc**）、デコーダー（**Dec**）の棒を加えます。動画処理の合算値を報告する機種は **Video** が 1 本です。

**CPU** 欄は全体、最も忙しいコア、RAM、各コアをまとめます。RAM の棒は使用率です。内蔵 3 ビューとも OS が報告する容量に基づき使用量と総容量を 10 進 GB で示します。**I/O** 欄はディスクの読み書き、ネットワークの受信（**Net RX**）と送信（**Net TX**）を対にし、各対で過去最高速度に基づく目盛りを共有します。低速時は KB/s 表示です。80×24 で GPU 4 基なら `Page Down` で CPU と I/O に移ります。

どちらのビューでも `↑` と `↓` でデバイスを選び、`Enter` で開閉します。ライブ表示中は `←` で閉じ、`→` で開きます。セッション中はプリセットや GPU の絞り込みを変えても状態を個別に保持します。枠が画面より高い場合、矢印は枠内をスクロールしてから次のデバイスに移ります。Page Up と Page Down でページ移動します。

`Space` で表示を止め、`←` と `→` で 1 サンプルずつ移動して同じ瞬間を比較します。停止時の最新値は `0s` にあります。`Space` でライブ表示に戻ります。履歴の閲覧中も計測は続きます。

- `[` で縮小、`]` で拡大し、30、60、300 秒を切り替えます。`0` で **F4** の履歴長と測定間隔に基づく期間に戻ります。拡大率は測定頻度に影響しません。`+` で速く、`-` で遅くします。
- H. Bars の論理 CPU 一覧が複数ページにわたる場合、Page Up と Page Down はまず一覧内を移動します。42 桁未満ではデバイス枠の上に全幅で表示します。他のデバイスへは矢印キーで移ります。
- H. Bars の `M` で全論理 CPU、高負荷の最大 4 コア、簡易表示を切り替えます。コア ID はハードウェア順です。
- `T` で以下のプリセットを切り替えます。Timelines と H. Bars はプリセット、選択デバイス、開閉状態を共有します。**Saved** は各ビュー固有の設定を使います。`V`、`S` の順に押すと設定を保存し **Saved** を表示します。

| プリセット | 比較する項目 |
| --- | --- |
| Activity（既定） | GPU 使用率と SM 稼働率、CPU 使用率と最高負荷コア、ディスクの読み書き、有効時の生成速度。H. Bars では VRAM、RAM、ネットワークも表示 |
| Saved | 設定したグラフ。クロック、VRAM、電力、温度の履歴を追加可能 |
| Inference | 生成とプロンプト処理速度、取得できる場合はキュー長、GPU 負荷、メモリコントローラー稼働率、消費電力 |
| Training | GPU 負荷と PCIe 転送量、CPU 平均、最高負荷コア、RAM、ディスク読み取り |
| Thermal | GPU 温度、ホットスポット、電力、クロック、取得可能なスロットリング情報 |

指標の横には最新値かカーソル位置の値が出ます。高さがあれば統計と目盛りも表示します。**Avg** は表示期間、**Peak** は右端から **V → Charts** で指定した期間をさかのぼります。どちらも欠損値は除きます。

各列は倍率と端末幅に応じた一定時間を表します。広いグラフでは 1 サンプルが複数列にまたがり、同じ列の複数サンプルは設定により最大値か平均値で表示します。最新列は更新され、確定した列は左端から消えるまで全サンプルを保持します。境界が列の途中でも **Avg** と **Peak** は正確な時刻を使います。カーソルは常に個々のサンプルを指します。基線の点はゼロ、空白は欠損、**N/A** は取得不可です。

余裕があれば **Scale** に範囲を表示します。百分率は 0～100%、電力は GPU が報告する上限か初期値 0～300 W です。温度、ホットスポット、コアとメモリのクロックは順に 0～100 °C、0～125 °C、0～3,000 MHz、0～14,000 MHz が表示の既定値です。華氏にしてもラベルだけが変わり、高さは同じです。

速度とキュー長の範囲は各系列の最高値に応じて段階的に広がり、ピークが画面外に出たり倍率を変えたりしても維持されます。

## ビューの設定 {#configure-this-view}

ダッシュボード上部で `V` を押します。矢印で移動と値の変更、スペースで切り替え、Tab で区画を移動します。広い端末では横にプレビューが出ます。`S` で保存、`Esc` で破棄します。`D` で現在のビューの既定値に戻し、`S` で保存します。

System Overview は端末サイズに追従します。行に余裕があれば GPU 負荷履歴、拡大した CPU と I/O グラフ、全体が収まればコア別メーターも表示します。低い画面ではネットワークは現在速度のみです。集計は Timelines と同じ Max または Avg と速度目盛りを使い、狭いほど 1 列の値が増えます。Timelines を停止・拡大しても概要は **F4** で指定した期間でライブ更新します。

**System Overview** でパネルを隠したり、CPU または RAM でプロセスを並べたりできます。**Top processes → Rows** が **Automatic** なら最大 32 件まで表示し、固定件数も選べます。サイズ変更後も設定は保持されます。Timelines と H. Bars は個別の指標一覧を持ち、Timelines にはグラフとピークの設定もあります。

カスタムビューの操作項目は JSON から決まります。行や列にタイトルを付けると中のウィジェットを一括で隠せます。反復レイアウトは各デバイスで設定を共有します。列数は上限で、狭い端末では縦に並びます。設定は `config.ini` に保存し JSON は変更しません。同名でもインポートしたコピーごとに設定は独立します。

`F4` または `C` で測定、指標の色、温度単位、言語、推論ソースを設定します。起動時の `--lang` または `AI_Z_LANG` は保存済みの言語より優先されます。

**Appearance** の **Color theme** を選びスペースで **Colorful** を試します。CPU は青、GPU は緑、メモリは紫、受信は青緑、送信はピンクです。`S` で全ビューに適用し、`Esc` でキャンセルします。既定は **Classic** です。

## コーディング支援ツールを使う {#use-a-coding-assistant}

[連携ガイド](../assistants.md)には測定値の確認、ダッシュボードの作成、設定変更に使える依頼文があります。

`F4` で **Config** を開き、設定下の **Use AI-Z with your coding assistant** 欄で **P Copy AI prompt** をクリックするか `P` を押します。同じマシンにアクセスできる Claude Code、Codex、Copilot などに貼り付け、次のように依頼します。

> CPU の履歴と各 GPU の VRAM の棒グラフを備えた Training ダッシュボードを作成し、検証して現在の Custom ビューに設定してください。

プロンプトには実行中のファイル名と内蔵ガイドの読み方が入ります。設定と測定値はコピーされません。支援ツールにはローカルコマンドの実行権限と、変更時は書き込み権限が必要です。外部編集後に AI-Z を再起動し `4` で選択したビューを開きます。

クリップボードが使えない場合、監視に使う実行ファイルで `ai-z --agent prompt` を実行し出力をコピーします。Linux は `wl-copy`、`xclip`、`xsel` または OSC 52 対応端末を使えます。

| コマンド | 取得できる内容 |
| --- | --- |
| `ai-z --agent guide` | 実例付きの単体 `SKILL.md`。スキルディレクトリの `ai-z/SKILL.md` に保存できます。 |
| `ai-z --agent paths` | 現在のアカウントの設定ファイルとビューディレクトリを示す JSON。 |
| `ai-z --agent defaults` | ビルドの既定値。 |
| `ai-z --agent schema` | ダッシュボードの JSON スキーマと使用可能な指標 ID。 |
| `ai-z --check-view FILE` | 検証結果。エラー時はゼロ以外の終了コード。 |
| `ai-z --snapshot` | マシンの測定値 1 回分の JSON。 |

## プレビューとインポート {#preview-and-import}

1. `4` で Custom を開き、再度 `4` または `Enter` で選択画面を開きます。
2. ビューに合わせて `4` でプレビューします。`Left` と `Right` で移動し、`Enter` で保存して開くか、`Esc` で選ばずに戻ります。
3. Custom または選択画面で `I` を押し、ローカル JSON パスか GitHub の **Raw** などの HTTPS 直接リンクを貼り付けます。検証後にローカルコピーが保存されます。`Enter` で選ぶと以降はオフラインでも使えます。

`5` で順に切り替えます。セッション中は `4` で最後に見たビューに戻ります。明示的に選んだビューは再起動後も保持されます。

## ダッシュボードの作り方 {#make-a-dashboard}

次の内容を `dashboard.json` に保存します。

```json
{
  "version": 1,
  "title": "CPU and Memory",
  "layout": {
    "type": "column",
    "children": [
      { "type": "timeline", "label": "CPU load", "metric": "cpu.usage" },
      { "type": "bar", "label": "RAM used", "metric": "ram.usage" }
    ]
  }
}
```

`ai-z --view dashboard.json` でインポートせずにプレビューできます。`--debug` を加えると模擬データを使います。共有には JSON ファイルか HTTPS 直接リンクを使います。

GPU Fleet はメモリコントローラー稼働率（`gpu.memory.activity`）と VRAM 占有率を分けて表示します。メモリクロック（`gpu.memory.clock`、MHz）と PCIe スループット（`gpu.pcie.rx`、`gpu.pcie.tx`、MB/s）もあります。どれも `value` と `timeline` に対応し、メモリ稼働率は `bar` も使えます。

## LLM 推論 {#llm-inference}

**System Overview**（`1`）には検出したサーバー、**Timelines**（`2`）には生成速度が出ます。各保存レイアウトで `V` を使って推論を隠せます。System Overview はスクロールでき、小さな端末でも全サーバーを確認できます。`./build/ai-z --debug` で実サーバーに接続せずにデモを試せます。

生成グラフの **server throughput** は同時リクエストの毎秒トークン数の合計です。約 1 秒ごとに測定します。初回、タスク変更、カウンターの欠損やリセット後は計算可能になるまで空白です。llama.cpp の空きスロットは 0 です。測定間に終わる短いリクエストの速度は **Last** で確認します。

### サーバーの検出 {#finding-servers}

Linux では 5 秒ごとにユーザーのプロセスを調べ、待ち受けソケットを対応サーバーと照合します。ループバックまたは全インターフェースで待ち受けるローカルサーバーにはループバックで接続します。履歴はサーバーごとに独立し、停止するとパネルが消え、再起動で新しい履歴が始まります。

| エンジン | 測定値 |
| --- | --- |
| [llama.cpp](https://github.com/ggml-org/llama.cpp/blob/master/tools/server/README.md) | `llama-server` の `/slots` から生成速度、稼働スロット、取得可能ならプロンプト処理とコンテキストを収集します。`--metrics` を有効にすると `/metrics` から保留リクエストと直近のスループットも得られます。 |
| [vLLM](https://docs.vllm.ai/en/stable/usage/metrics/) | `/metrics` でトークン速度、実行中と待機中のリクエスト、KV キャッシュ使用率、各期間の新しい観測の平均初回トークン時間（TTFT）を読みます。 |
| [Ollama](https://docs.ollama.com/api/ps) | `ollama serve` は `/api/ps` で読み込み済みのモデルを公開します。ライブのトークンカウンターがないためモデル情報だけを表示します。 |
| その他の Prometheus エクスポーター | サーバー URL と生成、プロンプトの一方または両方の正確なカウンター名を入力します。ラベル集合ごとの差分の合計を経過時間で割ります。累積トークン数を使ってください。 |

### 設定とログ {#settings-and-logs}

**F4 → Inference** を開きます。矢印で選び、スペースか Enter で変更します。Enter でテキストを適用、Ctrl+U で消去、Esc で編集を取り消し、**S** で設定を保存します。

- **Monitoring** は推論の全ポーリング、**Local discovery** は Linux のプロセススキャンを制御します。手動ソースだけを監視する場合は自動検出を切ります。
- **Server URL** に `http://127.0.0.1:8000` などの HTTP(S) ベース URL を追加します。コンテナの公開ポート、別ユーザーのサービス、リモートホスト、Windows に使います。信頼できる接続先を選んでください。短いタイムアウトの読み取り専用リクエストでプロキシを迂回し、リダイレクトを追いません。認証情報、クエリ、フラグメントを含む URL は拒否します。認証が必要な接続先には非対応です。
- **Read timing logs** で llama.cpp の完了済み計時と vLLM の直近の平均スループット 2 値を取得します。Linux では開いている `--log-file`、stderr/stdout のリダイレクト先の通常ファイル、サービスの systemd ジャーナルを調べます。ジャーナルには読み取り権限と `libsystemd.so.0` が必要です。初回は一致する最大 512 件またはファイルの 128 KiB まで検索します。数値の計時だけを保持し、端末やパイプの出力には触れません。
- **Timing log path** は llama.cpp または vLLM の計時行を含む通常ファイルを指定します。単独でもサーバー URL と併用でも使えます。コンテナではエクスポートしたログを指定できます。Docker ソケットにはアクセスしません。
- **Generation counter** と **Prompt counter** は手動の Prometheus エンドポイントを 2 種のライブ速度に対応付けます。内蔵エンジンでは空欄にします。

カスタムダッシュボードは表示専用です。サーバー URL やローカルファイルの指定、監視の有効化はできません。

### カスタムウィジェット {#custom-widgets}

`{ "type": "inferencePanel" }` で System Overview と同じパネルを追加します。ソースがないと自動で隠れます。独自のレイアウトには `llms` の反復を使います。反復外の `llm.*` は最初のサーバーを参照します。

```json
{
  "version": 1,
  "title": "Inference",
  "layout": {
    "type": "repeat",
    "source": "llms",
    "item": {
      "type": "column",
      "children": [
        { "type": "value", "label": "Model", "metric": "llm.model" },
        { "type": "timeline", "label": "Generation", "metric": "llm.generation" },
        { "type": "value", "label": "Last prompt", "metric": "llm.lastPrompt" }
      ]
    }
  }
}
```

| 指標 | ウィジェット | 意味 |
| --- | --- | --- |
| `llm.engine`, `llm.model`, `llm.source` | `value` | サーバー種別、モデル名、利用可能なソース |
| `llm.generation`, `llm.prompt` | `value`, `timeline` | 測定期間の毎秒出力トークン数とプロンプトトークン数 |
| `llm.lastGeneration`, `llm.lastPrompt` | `value` | 直近のログの速度または llama.cpp のスループット（tok/s） |
| `llm.active`, `llm.queued` | `value` | 実行中と待機中のリクエスト数 |
| `llm.ttft` | `value` | 直近の平均初回トークン時間（ミリ秒） |
| `llm.kv.usage` | `value`, `bar` | 報告した vLLM エンジンの KV キャッシュ平均使用率 |
| `llm.context.used`, `llm.context.size` | `value` | 稼働中の llama.cpp スロットバッファー内のトークン数と総容量 |

## 動画処理の稼働率 {#video-activity}

`{ "type": "gpuVideoBars" }` で GPU Fleet と同じ動画処理の棒を追加します。`gpus` の反復内ではカードごとに表示が決まり、反復外では最初の GPU を使います。

- 合算値のみの Radeon はアイドルの 0% でも **Video (VCN)** を 1 本表示します。
- 対応する NVIDIA など個別の値が得られる GPU は **Encoder** と **Decoder** を表示し、取得できない場合は `N/A` と示します。

特定の値には `gpu.encoder.usage`、`gpu.decoder.usage`、`gpu.video.activity` のいずれかと `value`、`bar`、`timeline` を組み合わせます。合算値を個別カウンターへ複製することはありません。該当する Radeon では H. Bars と Timelines でエンコードかデコードを有効にすると合算値が出ます。

## GPU ボードのセンサー {#gpu-board-sensors}

**GPU Fleet** を開くかリポジトリのルートで `./build/ai-z --view examples/views/gpu-fleet.json` を実行し、**Board sensors** までスクロールします。すべて `gpus` の反復内で使えます。欠損は空白となり、アイドル時のゼロは描画されます。

| 指標 | ウィジェット | 意味 |
| --- | --- | --- |
| `gpu.clock` | `value` | グラフィックスクロック（MHz） |
| `gpu.temperature.hotspot`, `gpu.temperature.memory` | `value`, `timeline` | ジャンクションと VRAM 温度（°C） |
| `gpu.power.limit` | `value` | 現在の電力上限（W） |
| `gpu.voltage` | `value`, `timeline` | グラフィックス電圧（mV） |
| `gpu.fan.rpm` | `value`, `timeline` | ファン回転数（RPM） |
| `gpu.fan.usage` | `value`, `timeline`, `bar` | PWM デューティ比（%） |
| `gpu.gtt.used` | `value`, `timeline` | GPU のグラフィックス変換テーブル経由のシステムメモリ使用量（GiB） |
| `gpu.gtt.total` | `value` | GTT 容量（GiB） |
| `gpu.video.activity` | `value`, `timeline`, `bar` | マルチメディアエンジン全体の稼働率（%） |
| `gpu.throttled` | `value` | ファームウェアがスロットリングを報告しているか |
| `gpu.ecc.correctable`, `gpu.ecc.uncorrectable`, `gpu.ecc.deferred` | `value` | 報告された ECC エラー数 |

Linux では取得可能なら AMD SMI がデバイスの ECC 合計を返します。代替の sysfs はメモリコントローラーが対象です。スロットリングの原因は複数あり、フラグだけで過熱とは断定できません。**F5** でプロセス別の描画と計算、VRAM、GTT を確認できます。詳細は [Linux での AMD 対応](../amd-linux.md)をご覧ください。

## PCIe の測定値 {#pcie-readings}

GPU Fleet は各 GPU の確立したリンクと転送量を表示します。例えば Gen4 x16 の片方向理論帯域幅は 31.5 GB/s です。転送がなくてもリンク速度はそのままの場合があります。

| 指標 | ウィジェット | 意味 |
| --- | --- | --- |
| `gpu.pcie.link` | `value` | 現在の世代とレーン数（例 Gen4 x16） |
| `gpu.pcie.capacity` | `value` | 現在のリンク速度での片方向理論帯域幅（GB/s） |
| `gpu.pcie.rx`, `gpu.pcie.tx` | `value`, `timeline` | GPU の受信量と送信量（MB/s） |
| `gpu.pcie.total` | `value`, `timeline` | 双方向合計の転送量（GB/s） |
| `gpu.pcie.status` | `value` | 利用可能なカウンター、推定状態、転送量が取得できない理由 |

Linux では AMD GPU ファームウェアのリンク情報を優先し、次に PCI デバイスの現在の速度と幅を使います。仮想マシンでは両者が異なる場合があります。転送量の項目はドライバーとカード次第です。

- **Estimated RX/TX** は Linux の [`pcie_bw` カウンター](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw)を使います。1 秒間のパケット数に最大ペイロードサイズを掛けるので、小さいパケットでは過大評価になる場合があります。
- **Combined only** はファームウェアが瞬間帯域幅を整数の GB/s で報告することを示します。この種の Instinct GPU では `gpu.pcie.total` を使います。RX と TX は `N/A` のままです。
- **No traffic counters** は対応する値がないことを示します。例えば `gpu_metrics` v1.3 で `pcie_bw` のない Radeon AI PRO R9700 が該当します。リンクと容量は表示される場合があります。

RX と TX は従来どおり 1 MB が 1,048,576 バイトの MB/s です。容量と合計は 10 進 GB/s を使います。RX と TX は 10 進 GB/s に換算して合計します。

Timelines と H. Bars で PCIe の片方を有効にすると、個別カウンターがない GPU では合算速度か診断も表示します。方向別の合計には RX と TX を個別に報告する GPU だけを含めます。

対応する NVIDIA GPU は NVML、Linux 上の対応 Intel GPU は Level Zero Sysman を使います。Intel ではビルド時に Level Zero ヘッダー（Ubuntu で vcpkg を使わない場合は `libze-dev`）が必要で、Intel Level Zero ドライバーも必要です。Xe ドライバーの Arc Pro B60 などカウンターが root 専用の場合、信頼できる AI-Z を明示的に `sudo` で実行します。リポジトリのルートでの例を示します。

```sh
sudo ./build/ai-z --view examples/views/gpu-fleet.json
```

別のサービスや `xpu-smi` のインストールは不要です。AI-Z は自動で権限を昇格しません。読み取れなければウィジェットに `N/A` と表示します。

## プリセットとスキーマ {#presets-and-schema}

- [Compute Grid](../../../examples/views/compute-grid.json) は CPU、RAM、GPU、電力の時系列を表示します。
- [GPU Fleet](../../../examples/views/gpu-fleet.json) は GPU ごとにカードを表示します。
- [System Overview](../../../examples/views/system-overview.json) は LLM 推論、CPU、メモリ、I/O、主要プロセスを表示します。
- [Compact Meters](../../../examples/views/compact-meters.json) はコア別の棒グラフと GPU の概要を表示します。

ダウンロードしたプリセットと同じ場所に [JSON スキーマ](../../../examples/views/view.schema.json)を置くとエディターで検証できます。LLM に下書きを依頼する際は、スキーマと [AI-Z カスタムビュースキル](https://github.com/ai-z/ai-z/blob/master/.github/skills/ai-z-custom-views/SKILL.md)を渡してください。
