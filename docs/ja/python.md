# Python ガイド

Linux の Python プロセスから `aiz` でハードウェアを計測します。ネイティブバインディングでターミナル版と同じ C++ コレクターを呼び出すため、別の端末で AI-Z を起動する必要はありません。

## ライブラリのインストール {#install-the-library}

[PyPI パッケージ](https://pypi.org/project/ai-z/)の名前は **ai-z** です。**aiz** としてインポートします。0.5.1 の wheel は Linux x86-64 上の CPython 3.9～3.14 向けにビルドします。未リリースのソースからインストールするには、C++20 ツールチェーンを用意し、リポジトリのルートで `python -m pip install ./python` を実行します。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade ai-z
python -c "import aiz; print(aiz.__version__)"
```

旧版 0.3.1 のコマンドを使っていた場合、ターミナルのダッシュボードを引き続き利用するには、更新前に[単体版アプリ](installation.md)を別途インストールしてください。

## 初めての計測 {#take-your-first-sample}

CPU 使用率と I/O 速度には 2 回の観測が必要です。コレクターを初期化し、処理を少し進めてから同じスレッドで測定します。

```python
import time
import aiz

metrics = aiz.Metrics()
metrics.prime()
time.sleep(0.5)
sample = metrics.sample()

cpu = sample["cpu_pct"]
ram = sample["ram"]
if cpu is not None:
    print(f"CPU  {cpu:.1f}%")
if ram is not None:
    print(f"RAM  {ram.used_gib:.1f} / {ram.total_gib:.1f} GiB")
```

基準値がない場合、CPU 使用率とディスクおよびネットワークの速度は `None` になります。カウンターのリセットでも欠損が生じることがあります。ゼロは活動がなかったことを示す実測値です。整形前に `None` かどうかを明示的に判定してください。

0.5.1 では `aiz.to_dict(sample)` で再計測せずに上の結果を出力できます。JSON に変換できる新しい測定値を取得するには `aiz.snapshot()` を呼び出します。

```python
import json
import aiz

print(json.dumps(aiz.snapshot(), allow_nan=False))
```

## すべての GPU を調べる {#inspect-every-gpu}

```python
import aiz

for gpu in aiz.sample_all_gpus():
    print(f"GPU {gpu.index}  {gpu.name}  ({gpu.source})")
    if gpu.util_pct is not None:
        print(f"  Busy  {gpu.util_pct:.1f}%")
    if gpu.vram_used_gib is not None:
        print(f"  VRAM  {gpu.vram_used_gib:.2f} GiB")
    if gpu.power_watts is not None:
        print(f"  Power {gpu.power_watts:.1f} W")
```

GPU が見えない環境でもループは動作します。足りない場合は `aiz.enumerate_gpus()` とドライバーの一覧を照合します。Linux DRM と AI-Z の番号の違いは [GPU の検出](python-api.md#gpu-discovery)をご覧ください。

## GPU と推論の指標を連続して取得する {#stream-gpu-and-inference-metrics}

GPU の定期計測には `aiz.dmon()` を使います。セッションごとに同じリーダーを使い、区間ごとの指標に必要な履歴を保持します。初回はすぐに計測します。各回の結果はリストで、利用できる GPU がない場合は空になります。

```python
import aiz

for devices in aiz.dmon(interval=0.5, count=4):
    for gpu in devices:
        print(gpu.index, gpu.vram_util_pct, gpu.memory_activity_pct, gpu.pcie_load_pct)
```

GPU の稼働状況と推論スループットを比較するには、サーバーごとに `aiz.InferenceSampler()` を作成し、`/metrics` のレスポンス本文を渡します。次の例は 2 秒間隔の測定値を再生します。

```python
import aiz

server = aiz.InferenceSampler()
server.sample("vllm:generation_tokens_total 50", timestamp=10)
reading = server.sample("vllm:generation_tokens_total 90", timestamp=12)
if reading is not None:
    print(reading.engine, reading.generation_tps)
```

2 秒間でカウンターが 40 トークン増えたので、結果は毎秒 20 トークンです。リアルタイムの計測では `timestamp` を省略すると単調時計を使います。プロセス監視と llama.cpp のスロットについては[計測セッション](python-api.md#sampling-sessions)をご覧ください。

## 短時間のログを取る {#log-a-short-run}

`monitor.py` として保存し、処理と並行して `python monitor.py > samples.csv` を実行します。10 回測定し、毎回 1 行ずつ、報告された GPU 使用率の最大値を書き込みます。値が得られない場合は空欄です。

```python
import csv
import sys
import time
import aiz

writer = csv.writer(sys.stdout)
writer.writerow(["elapsed_s", "cpu_pct", "ram_gib", "max_gpu_pct"])
metrics = aiz.Metrics()
metrics.prime()
start = time.monotonic()

for _ in range(10):
    time.sleep(1)
    sample = metrics.sample()
    ram = sample["ram"]
    loads = [gpu.util_pct for gpu in sample["gpus"]
             if gpu.util_pct is not None]
    writer.writerow([
        round(time.monotonic() - start, 3),
        sample["cpu_pct"],
        ram.used_gib if ram is not None else None,
        max(loads, default=None),
    ])
```

収集にも時間がかかるので実際の経過時間を使います。学習ループの前に一度初期化し、数ステップごとにステップ番号と測定値を記録します。

## ベンチマークの実行 {#run-benchmarks}

ベンチマーク API を使うには、開発版のリポジトリのルートで `python -m pip install ./python` を実行します。リリース済みの 0.5.1 にはこれらの関数がありません。次の例では負荷テストを実行せずに FP32 に対応する GPU バックエンドを調べてから、CPU のメモリコピーテストだけを実行します。

```python
import json
import aiz

for test in aiz.list_benchmarks(device="gpu", metrics=["fp32"]):
    print(test["device"], test["backend"], test["error"] or "ready")

results = aiz.benchmark(device="cpu", metrics=["memory"])
print(json.dumps(results, indent=2, allow_nan=False))
```

インデックス 0 の GPU が AMD 製なら、`aiz.benchmark(gpu=0, backend="hip", metrics=["fp32", "vram_read"])` でテストを指定できます。測定値を使う前に `success` を確認してください。進捗コールバック、HTML レポート、単位については[ベンチマーク API](python-api.md#benchmarks)を参照してください。

`aiz.list_benchmarks(category="projections")` で負荷をかけずに指標のキーを確認できます。この例は GPU 0 の利用可能な各バックエンドで [Q4_K の FFN 拡張](benchmarks.md#projection-shapes-and-formats) を測ります。

```python
import aiz

for row in aiz.benchmark(category="projections", gpu=0, metrics=["ffn_up_q4_k"]):
    print(row["backend"], row["summary"] if row["success"] else row["error"])
```

## コレクターの選択 {#choose-a-collector}

関連する値は `Metrics` でまとめて取得できます。`aiz.sample_ram()` など必要な関数だけを呼ぶこともできます。速度の測定状態はスレッドごとに保持されます。2 回の `Metrics.sample()` の間に `sample_cpu()` を呼ぶと、そのスレッドの次回の CPU 基準値が変わります。戻り値の型は [API リファレンス](python-api.md)をご覧ください。
