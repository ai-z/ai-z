# CLI リファレンス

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

リポジトリのルートで GPU Fleet プリセットを試します。

```sh
ai-z --check-view examples/views/gpu-fleet.json
ai-z --debug --view examples/views/gpu-fleet.json
```

## JSON スナップショット {#json-snapshots}

ダッシュボードを開かずに 1 回分の測定値をファイルに書き込みます。

```sh
ai-z --snapshot > snapshot.json
```

JSON オブジェクトには UTC の `timestamp` と `devices` 配列が含まれます。`device_type` で項目を選びます。測定値には単位が付き、フィールドの欠落は取得不能を示します。GPU の `vram_util` と旧フィールド `mem_util` は VRAM 占有率、`memory_activity` はメモリコントローラーの稼働率です。

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

`ai-z --snapshot --snapshot-loop 1000` は **Ctrl+C** を押すまで毎秒更新します。既定の間隔は 500 ms です。サンプルごとに画面を消去します。機械処理用のログには単発のスナップショットか [Python サンプラー](python.md#log-a-short-run)を使います。

## レポート {#reports}

- `ai-z --hardware` はハードウェアレポートを出力して終了します。
- `ai-z --bench-report` は[ベンチマーク一式](benchmarks.md)を実行し、HTML の保存先を表示します。既存の結果だけを出力するには Benchmarks で **2** を押します。

## Windows の診断 {#windows-diagnostics}

欠けている指標に対応するコマンドを実行します。ポータブル版では `.\ai-z.exe` を使います。

| オプション | 診断対象 |
| --- | --- |
| `--diag-pcie` | PCIe リンクの詳細 |
| `--diag-adlx` | AMD ADLX |
| `--diag-igcl`, `--diag-igcl-full` | Intel Graphics Control Library |
| `--diag-d3dkmt` | D3DKMT VRAM |
| `--diag-pdh-gpu` | Windows GPU メモリカウンター |

## 構成ファイル {#configuration-files}

`ai-z --agent paths` で使用中の設定とビューの場所を確認します。Linux の既定は `~/.config/ai-z/`、XDG 設定時は `$XDG_CONFIG_HOME/ai-z/` です。設定は `config.ini`、インポートしたレイアウトは `views/` にあります。外部で編集したら AI-Z を再起動します。
