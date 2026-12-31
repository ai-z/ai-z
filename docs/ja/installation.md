# インストール

ハードウェアの監視とベンチマークには単体版の AI-Z をインストールします。Linux スクリプトで測定値を取得する場合は [Python ガイド](python.md)をご覧ください。両方を同じマシンにインストールできます。

> **0.4.0 から更新する場合** AI-Z 0.5.0 以降で新しいショートカット、刷新したプロセス画面、VRAM ベンチマーク、コーディング支援機能が使えます。Linux では現在のバージョンを `ai-z --version` で確認できます。

## Ubuntu と Debian {#ubuntu-and-debian}

### Ubuntu PPA {#ubuntu-ppa}

**x86-64 Ubuntu** では[署名済みの AI-Z PPA](https://launchpad.net/~ai-z/+archive/ubuntu/stable/+packages) を使うと APT で更新できます。22.04 LTS (Jammy)、24.04 LTS (Noble)、26.04 LTS (Resolute) に対応しています。

> **署名のない旧リポジトリから移行する場合** `sudoedit /etc/apt/sources.list.d/ai-z.list` を実行し、`https://www.ai-z.org/` を含む行の先頭に `#` を追加します。ファイルを保存してから PPA を追加してください。

```sh
sudo add-apt-repository ppa:ai-z/stable
sudo apt update
sudo apt install ai-z
```

Ubuntu で `add-apt-repository` が見つからない場合は `sudo apt install software-properties-common` を実行し、上のコマンドを再度実行してください。

### Debian パッケージの個別インストール {#standalone-debian-package}

**x86-64 Debian** または Ubuntu に個別にインストールするには、[最新の .deb パッケージ](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb)をダウンロードし、APT でインストールします。ビルド環境は Ubuntu 22.04 です。

```sh
curl -fLO https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb
sudo apt install ./ai-z-linux-amd64.deb
```

新版の公開後に同じコマンドを実行すると更新できます。

## Linux ポータブル版 {#portable-linux}

**x86-64 Linux** ではパッケージマネージャーや管理者権限がなくても、フォルダーから直接起動できます。glibc 2.34 以降と GCC 12 以降のランタイムライブラリが必要です。

[最新リリース](https://github.com/ai-z/ai-z/releases/latest)の **Assets** から `ai-z-linux-amd64.tar.gz` をダウンロードし、保存先で次のコマンドを実行します。

```sh
tar -xzf ai-z-linux-amd64.tar.gz
./ai-z-linux-amd64/ai-z
```

ライブラリが見つからない場合は、`GLIBCXX_3.4.30` を含む `libstdc++.so.6` と `libgcc_s.so.1` を確認してください。GPU の計測とベンチマークにはシステムのドライバーを使います。ポータブル版のない旧版や musl を使う環境では[ソースからビルド](#build-from-source)してください。

どのディレクトリからでも `ai-z` を実行できるように、`PATH` の通った場所にインストールします。アーカイブに `ai-z-probe` が含まれる場合は同じ場所に置いてください。AI-Z はこの補助プログラムで NVML と従来の ROCm SMI の呼び出しを別プロセスに分離します。`~/.local/bin` に置く場合は次のようにします。

```sh
install -Dm755 ai-z-linux-amd64/ai-z "$HOME/.local/bin/ai-z"
if [ -f ai-z-linux-amd64/ai-z-probe ]; then
    install -Dm755 ai-z-linux-amd64/ai-z-probe "$HOME/.local/bin/ai-z-probe"
fi
```

更新時は両方のファイルを同じアーカイブからコピーします。独自のプログラムに `aiz-core` をリンクする場合は、対応する補助プログラムを実行ファイルと同じ場所に置くか、絶対パスを `AI_Z_PROBE_PATH` に設定してください。

## Windows {#windows}

AI-Z の動作には Windows 11 x64（ビルド 22000 以降）が必要です。[インストーラー](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe)か[ポータブル版 ZIP](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip) を選びます。ZIP は先に展開してください。

WinGet でインストールするには、次のコマンドを実行します。

```powershell
winget install --id AI-Z.AI-Z --exact --source winget
```

WinGet の更新には審査があります。最新版が必要な場合は、上記の GitHub のリンクからダウンロードしてください。

バージョン 0.5.1 以降では `ai-z` を実行すると**実験段階のデスクトップ GUI** が開きます。画面と機能は開発中です。スタートメニューからも起動できます。ターミナルコマンドは `ai-z dmon` と `ai-z benchmark` の 2 つで、オプションと出力は Linux と共通です。ZIP の展開先で次を実行します。

```powershell
.\ai-z.exe dmon -c 2 -d 0.5 --csv
.\ai-z.exe benchmark
```

実行ファイルに PATH が通っていない場合は、ガイドの `ai-z` を `.\ai-z.exe` に読み替えてください。

## 初回起動 {#first-launch}

Linux では `ai-z --version` と `ai-z --hardware` でインストールを確認します。`ai-z` を起動し、数回のサンプリングを待ちます。取得できる指標はドライバーによって異なります。`ai-z --debug` でプロセス、時系列グラフ、推論のデモを試せます。

NVIDIA ドライバーには NVML と CUDA ドライバーライブラリが含まれます。CUDA の行列テストには cuBLAS 11 以降も必要です。その他の CUDA テストは CUDA Toolkit なしで動作します。オプションの AMD SMI と ROCm (HIP) については [Linux での AMD GPU の利用](amd-linux.md)をご覧ください。

64 ビット環境の Intel GPU テストでは、**oneAPI** 列が Level Zero ローダー（Linux は `libze_loader.so.1`、Windows は `ze_loader.dll`）を読み込みます。対応する Intel GPU ドライバーも必要です。どちらもなくてもアプリは起動します。Ubuntu パッケージにはテスト用カーネルが含まれ、oneAPI ツールキットは不要です。ソースビルドでは `-DAI_Z_ENABLE_LEVEL_ZERO=OFF` で Level Zero テストと Sysman を無効にできます。

## ソースからビルド {#build-from-source}

### Linux でのビルド {#linux-build}

Linux で同梱のターミナル UI を使うには、C++20 コンパイラー、Git、CMake、pkg-config、libcurl と nlohmann-json の開発パッケージをインストールします。任意で OpenCL と Vulkan のヘッダーを追加すると、対応するランタイムがある環境で各ベンチマークを実行できます。Ubuntu と Debian では次のコマンドで依存関係をインストールします。

```sh
sudo apt install build-essential git cmake pkg-config libcurl4-openssl-dev nlohmann-json3-dev opencl-headers ocl-icd-opencl-dev libvulkan-dev
```

次に Linux でデフォルトブランチをビルドします。

```sh
git clone https://github.com/ai-z/ai-z.git
cd ai-z
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
./build/ai-z
```

以降の手順でこのビルドを使うには `./build/ai-z` を実行します。OpenCL と Vulkan を省く場合はヘッダーをインストールせず、構成コマンドに `-DAI_Z_ENABLE_OPENCL=OFF -DAI_Z_ENABLE_VULKAN=OFF` を追加します。

コンパイラーの警告を増やすには、構成コマンドに `-DAI_Z_ENABLE_WARNINGS=ON` を追加します。

Linux で vcpkg を使う場合は、`curl`、`zip`、`unzip`、`tar` をインストールします。リポジトリのルートで次のコマンドを実行すると、vcpkg サブモジュールを使って別のディレクトリにビルドできます。

```sh
git submodule update --init vcpkg
./vcpkg/bootstrap-vcpkg.sh
cmake -S . -B build-vcpkg -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build-vcpkg --parallel 4
./build-vcpkg/ai-z
```

### Debian パッケージの作成 {#build-a-debian-package}

Linux で Release ビルドを終えたら、リポジトリのルートで CPack を実行します。Ubuntu 22.04 に対応させるには、22.04 のシステムまたはコンテナーでビルドとパッケージ作成を行います。新しいディストリビューションで作成したパッケージは、より新しい `libc6` や `libstdc++6` を必要とする場合があります。

vcpkg を使ってビルドした場合は、`--config` に `build-vcpkg/CPackConfig.cmake` を指定します。

```sh
sudo apt install dpkg-dev
cpack --config build/CPackConfig.cmake -G DEB -B build/deb
```

ローカルにインストールするには、例のファイル名を CPack が出力したファイル名に置き換えます。

```sh
sudo apt install ./build/deb/ai-z_0.5.0_amd64.deb
```

### Windows でのビルド {#windows-build}

Visual Studio 2022 の「C++ によるデスクトップ開発」、Git、CMake、`gui/win/global.json` で指定した x64 版 .NET SDK をインストールします。Developer PowerShell で次のコマンドを実行します。

```powershell
git clone --recurse-submodules https://github.com/ai-z/ai-z.git
cd ai-z
.\vcpkg\bootstrap-vcpkg.bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
.\build\Release\ai-z.exe
```

最後のコマンドで Windows 11 x64 の実験版 GUI が開きます。ターミナルでは `.\build\Release\ai-z.exe dmon --help` で監視オプションを確認し、`.\build\Release\ai-z.exe benchmark` でベンチマークを実行できます。
