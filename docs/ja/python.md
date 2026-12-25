# Python ガイド

Linux の Python プロセスから `aiz` でハードウェアを計測します。ネイティブバインディングでターミナル版と同じ C++ コレクターを呼び出すため、別の端末で AI-Z を起動する必要はありません。

## ライブラリのインストール {#install-the-library}

[PyPI パッケージ](https://pypi.org/project/ai-z/)は Linux x86-64 向けに CPython 3.9～3.12 用 wheel を提供します。**ai-z** をインストールし、**aiz** をインポートします。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade ai-z
python -c "import aiz; print(aiz.__version__)"
```

旧版 0.3.1 のコマンドを使っていた場合は、更新前に[単体版アプリ](installation.md)を別途インストールしてください。ダッシュボード、プロセス確認、ベンチマークにはアプリを使います。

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

欠損値は `None` です。ゼロは有効なので、整形前に明示的に判定します。基準値のない最初の速度測定ではゼロまたは `None` が返ることがあります。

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

## コレクターの選択 {#choose-a-collector}

関連する値は `Metrics` でまとめて取得できます。`aiz.sample_ram()` など必要な関数だけを呼ぶこともできます。速度の測定状態はスレッドごとに保持されます。2 回の `Metrics.sample()` の間に `sample_cpu()` を呼ぶと、そのスレッドの次回の CPU 基準値が変わります。戻り値の型は [API リファレンス](python-api.md)をご覧ください。
