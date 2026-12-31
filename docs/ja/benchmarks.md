# ベンチマークの実行

Windows 11 の実験段階の GUI では「Benchmarks」からテスト一式を実行したり、保存済みの AI-Z HTML レポートを開いたりできます。Windows と Linux の `ai-z benchmark` は結果表を標準出力に、進捗を標準エラー出力に書き出します。以下のキー操作は Linux のダッシュボード向けです。

ダッシュボードで **F3** または **B** を押し、デバイスとバックエンド別に結果を比較します。行は処理の種類、GPU の列は Intel oneAPI (Level Zero)、CUDA、[ROCm (HIP)](amd-linux.md#rocm-benchmarks)、Vulkan、OpenCL などの計算 API に対応します。

列見出しと HTML には Level Zero API、HIP を提供する ROCm、各 GPU が報告する Vulkan と OpenCL API のバージョンが表示されます。**Hardware** のシステム Vulkan ローダーと OpenCL プラットフォームのバージョンは GPU の値と異なる場合があります。狭い画面ではテストを選んでステータス行で確認します。不明な場合はバックエンド名だけが表示されます。

## カテゴリーを選ぶ {#choose-a-category}

ページを開くと **Basic tests** が選択されています。左ペインの **↑/↓** でカテゴリーを選びます。端末では **Tab** で一覧と結果を切り替え、一覧から **→** または **Enter** で表に移動できます。幅の狭い端末では片方のペインを表示します。Windows ではカテゴリーを選んで **Run benchmarks** を押します。

| カテゴリー | テスト内容 |
| --- | --- |
| Basic tests | 従来の演算、GEMM、VRAM、ホスト転送、CPU の各テスト。 |
| Inference shapes | 1024 × 2048 の同じ重み行列を使い、1 トークン行のデコードと 128 行のプリフィルに相当する FP32 投影を測定します。OpenCL GPU と ONNX Runtime を導入した CPU で実行できます。結果は GFLOPS、詳細には投影 1 回あたりのマイクロ秒も表示されます。 |
| Memory scaling | OpenCL GPU では 4 KiB、1 MiB、64 MiB のアップロードとダウンロードを測ります。CPU の単一スレッドコピーは各バッファーを 32 KiB、1 MiB、32 MiB に変え、読み書き両方のバイト数を数えます。 |

各投影は呼び出し間で同じ重みを再利用します。GPU では入力を GPU メモリに置いた状態でデバイスの実行時間を計測し、CPU では ONNX Runtime の呼び出し時間を計測します。投影時間はこの行列演算 1 回分の値です。

## 個別のテスト {#run-a-single-test}

1. **Basic tests** を選んで **Tab** を押し、GPU を選びます。**↑** または **↓** で **VRAM Copy** に移動します。**←** または **→** で利用可能なバックエンドを選びます。
2. **Enter** で選択したセルを実行し、GB/s 単位の結果を読み取ります。**D** で詳細行にバッファーサイズが表示されます。
3. 同じ行の次のバックエンドでも実行します。比較時はデバイス、負荷、電源設定を揃えます。

[![GeForce RTX 4060 Ti の VRAM Copy で CUDA、Vulkan、OpenCL の結果を表示](../../screenshots/benchmarks.png)](../../screenshots/benchmarks.png)

図の 3 つの VRAM Copy の結果は同一の RTX 4060 Ti での 1 回の実行結果です。他の行の点は未実行を表します。

GPU の算術、行列、VRAM テストでは **D** でバッチサイズと時間のばらつきも表示します。`median of 5 x 12` は各 12 回のディスパッチを 5 バッチ測り、所要時間の中央値を使う意味です。ばらつきが大きい場合は比較前に負荷とクロックを確認します。

**Space** でデバイスを開閉し、**D** で利用できないテストも表示します。ビルド設定、ランタイム、ハードウェア機能の不足、デバイスの識別失敗などでバックエンドが使えない場合があります。

## テストの選び方 {#choose-the-right-test}

| 調べたいこと | テスト | 単位 |
| --- | --- | --- |
| ホストと GPU 間の転送速度 | Host to GPU と GPU to host | 方向別 GB/s |
| カーネルによるデバイスメモリの転送速度 | VRAM Read、Write、Copy | GB/s |
| 精度別の浮動小数点演算速度 | FP16、FP32、FP64 | FP16、FP32 は TFLOPS、FP64 は GFLOPS |
| パック整数の内積演算速度 | INT4 と INT8 | TOPS |
| GPU の密行列乗算速度 | FP16 GEMM、BF16 GEMM、INT8 GEMM | 浮動小数点は TFLOPS、INT8 は TOPS |
| CPU の単一スレッドによるメモリコピー速度 | CPU メモリ帯域幅 | GB/s |
| ONNX Runtime による CPU 行列乗算速度 | ONNX FP32 MatMul | GFLOPS |

**アスタリスク（\*）はエミュレーションを示します。** 例えば INT4 を展開して幅の広い整数で演算する場合です。同じ実行方式の結果を比較します。計時、演算数、検証は[測定の仕組み](methodology.md)をご覧ください。

## Intel GPU と行列テスト {#intel-gpus-and-matrix-tests}

対応する Intel GPU では **oneAPI** が Level Zero ドライバー経由で動作します。OpenCL と Vulkan も個別に選択できます。**D** で利用できない理由を確認します。例えばホストメモリを共有する GPU は ホスト転送テストを省略します。

密行列の乗算は **GEMM** 行で測ります。Intel はドライバーが対応していればサブグループ行列命令（DPAS）を使います。NVIDIA は cuBLAS、Linux の AMD は rocBLAS を使います。これらの BLAS ライブラリが必要なのは対応する行列テストだけです。他の FP16 と INT8 行はベクトル演算とパック内積を測るため、分けて比較します。

## 一括実行 {#run-the-suite}

`ai-z benchmark` はハードウェアの検出中と各テストの実行中に進捗を表示します。利用可能なすべてのテストが完了すると、ベンチマーク画面と同じ結果の表を出力してシェルに戻ります。`ai-z benchmark > results.txt` で表だけを保存できます。進捗は標準エラー出力に表示されます。測定に失敗すると、デバイス、テスト名、理由を標準エラー出力に書き、終了コード 1 を返します。利用できないテストはスキップします。 基本テストが既定です。上級テストは `ai-z benchmark --category inference` または `ai-z benchmark --category memory` で実行します。

ベンチマーク画面では **1** で、折りたたみ中のデバイスを含め、選んだカテゴリーのテストを実行します。**Esc** で現在のテスト完了後に停止します。学習や推論とリソースを取り合うため、基準値の測定中は他の処理を止めます。

AI-Z のビルド、ドライバー、GPU、バックエンド、電源設定を記録し、デバイスが温まってから再測定します。変動があれば[時系列グラフ](monitoring.md#compare-live-bars-and-timelines)で温度、クロック、消費電力を確認します。

## HTML レポートの出力 {#export-an-html-report}

**2** で選んだカテゴリーの取得済み結果を出力します。未実行のセルはそのままです。シェルから基本テストを新たに実行してレポートを作るには次を使います。

```sh
ai-z --bench-report
```

表示されたパスの HTML を開きます。コマンドラインのレポートでは実行不可は `n/a`、失敗は `FAIL` と理由で示します。共有前にハードウェア情報を確認してください。
