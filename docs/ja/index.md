# AI-Z ドキュメント

Windows 11 x64 では `ai-z` で**実験段階の GUI** が開きます。Windows のターミナルでは `ai-z dmon` が GPU の測定値を出力し、`ai-z benchmark` がベンチマークを実行します。ターミナルダッシュボードとそのキー操作は Linux 向けです。

## クイックスタート {#quick-start}

Linux では `ai-z --version` でインストール済みのバージョンを確認できます。ドキュメントには既定で最新リリースの内容が表示されます。ページ上部のバージョンメニューから、特定のリリースを選ぶか、`master` を選んで開発中の変更を確認できます。

[AI-Z をインストール](installation.md)し、ターミナルで `ai-z` を実行すると、マシンの状態が表示されます。Linux でモデルを起動せずにダッシュボードを試すには、内蔵デモを使います。

```sh
ai-z --debug
```

**2** で時系列グラフ（Timelines）、**3** で DMON、**F5** でプロセス一覧（Processes）を表示します。ダッシュボードで **1** を押すとシステム概要（System Overview）に戻ります。ヘルプは **F1**、終了は **Q** です。

## ワークロードを監視する {#monitor-a-workload}

モデルを起動し、[時系列グラフ](monitoring.md)で生成速度と GPU の稼働状況を見比べます。VRAM がいっぱいになったら、[プロセス一覧](processes.md)でメモリを確保したプロセスの PID を調べます。デバイスとドライバーは[ハードウェア](hardware.md)で確認できます。

**3** で [DMON](custom-views/index.md#preview-and-import) を開くと GPU の測定値が表で更新されます。**4** で H. Bars やインストール済みのビューを選んだり、独自のビューを作るためのプロンプト例を確認したりできます。

## ベンチマークを実行する {#run-benchmarks}

**F3** で [GPU バックエンドを比較](benchmarks.md)したり、CPU のメモリ帯域幅やホストと GPU 間の転送速度を測定したりできます。演算回数の数え方、転送時間の測定、結果の検証については[測定の仕組み](methodology.md)をご覧ください。

## コーディング支援ツールと連携する {#connect-a-coding-assistant}

**F4** で **Config** を開き、**P** を押します。プロンプトを Claude Code、Codex、Copilot のいずれかに貼り付け、ダッシュボードの作成やローカルの測定値の要約を依頼します。[連携ガイド](assistants.md)には実例と読み取り専用の練習課題があります。

## Python API を使う {#use-the-python-api}

[Linux 用 Python パッケージ](python.md)から C++ のコレクターを直接呼び出せます。学習ステップや推論時間と一緒に測定値を記録できます。フィールドと単位は [API リファレンス](python-api.md)をご覧ください。

```python
import aiz

for gpu in aiz.sample_all_gpus():
    print(gpu.name, gpu.vram_used_gib, gpu.vram_total_gib)
```
