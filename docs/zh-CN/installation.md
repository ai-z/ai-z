# 安装

安装独立版 AI-Z 即可监控硬件并运行基准测试。要在 Linux 脚本中采集数值，请参阅 [Python 指南](python.md)。两者可安装在同一台机器上。

> **从 0.4.0 升级？** 安装 AI-Z 0.5.0 或更高版本即可使用新的仪表盘快捷键、改版的进程页、显存基准测试和编程助手工具。在 Linux 上，用 `ai-z --version` 查看当前版本。

## Ubuntu 和 Debian {#ubuntu-and-debian}

### Ubuntu PPA {#ubuntu-ppa}

在 **x86-64 Ubuntu** 上使用[已签名的 AI-Z PPA](https://launchpad.net/~ai-z/+archive/ubuntu/stable/+packages)，通过 APT 获取更新。支持 22.04 LTS (Jammy)、24.04 LTS (Noble) 和 26.04 LTS (Resolute)。

> **从旧的未签名仓库迁移？** 运行 `sudoedit /etc/apt/sources.list.d/ai-z.list`，在包含 `https://www.ai-z.org/` 的行首添加 `#`。保存文件后再添加 PPA。

```sh
sudo add-apt-repository ppa:ai-z/stable
sudo apt update
sudo apt install ai-z
```

如果 Ubuntu 找不到 `add-apt-repository`，运行 `sudo apt install software-properties-common` 后重试上述命令。

### 独立 Debian 软件包 {#standalone-debian-package}

在 **x86-64 Debian** 上或需要在 Ubuntu 上单独安装时，下载[最新的 .deb 软件包](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb)并用 APT 安装。此包在 Ubuntu 22.04 上构建。

```sh
curl -fLO https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb
sudo apt install ./ai-z-linux-amd64.deb
```

新版本发布后，重新执行这些命令即可更新。

## Linux 便携版 {#portable-linux}

在 **x86-64 Linux** 上，可直接从文件夹运行 AI-Z，无需包管理器或管理员权限。发行版需提供 glibc 2.34 及以上版本和 GCC 12 及以上版本的运行库。

从[最新版本](https://github.com/ai-z/ai-z/releases/latest)的 **Assets** 下载 `ai-z-linux-amd64.tar.gz`。在下载目录中运行以下命令。

```sh
tar -xzf ai-z-linux-amd64.tar.gz
./ai-z-linux-amd64/ai-z
```

如提示缺少库，请检查是否有提供 `GLIBCXX_3.4.30` 的 `libstdc++.so.6` 以及 `libgcc_s.so.1`。GPU 指标和基准测试使用系统已安装的驱动。若旧版本没有便携包，或发行版使用 musl，请参阅[从源码构建](#build-from-source)。

要在任意目录运行 `ai-z`，请将它安装到 `PATH` 中的目录。如果压缩包包含辅助程序 `ai-z-probe`，请将两个文件放在同一目录。AI-Z 通过该程序隔离 NVML 和旧版 ROCm SMI 调用。以 `~/.local/bin` 为例，运行以下命令。

```sh
install -Dm755 ai-z-linux-amd64/ai-z "$HOME/.local/bin/ai-z"
if [ -f ai-z-linux-amd64/ai-z-probe ]; then
    install -Dm755 ai-z-linux-amd64/ai-z-probe "$HOME/.local/bin/ai-z-probe"
fi
```

更新时，请从同一个压缩包复制这两个文件。如果自己的程序链接了 `aiz-core`，请将配套的辅助程序放在可执行文件旁，或将 `AI_Z_PROBE_PATH` 设为该辅助程序的绝对路径。

## Windows {#windows}

AI-Z 需要 Windows 11 x64（内部版本 22000 或更高）。请选择[安装程序](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe)或[便携版 ZIP](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip)。便携版请先解压。

使用 WinGet 安装时，请运行以下命令。

```powershell
winget install --id AI-Z.AI-Z --exact --source winget
```

WinGet 上的更新需要审核。如需最新版本，请使用上方的 GitHub 下载链接。

从 0.5.1 版开始，运行 `ai-z` 会打开**实验性桌面图形界面**。界面和功能仍在开发中，也可从「开始」菜单启动。两个终端命令分别是 `ai-z dmon` 和 `ai-z benchmark`，选项和输出与 Linux 相同。在 ZIP 解压目录中运行

```powershell
.\ai-z.exe dmon -c 2 -d 0.5 --csv
.\ai-z.exe benchmark
```

若可执行文件不在 PATH 中，请将指南中的 `ai-z` 换成 `.\ai-z.exe`。

## 首次启动 {#first-launch}

在 Linux 上，运行 `ai-z --version` 和 `ai-z --hardware` 验证安装。启动 `ai-z`，等待几次采样。可用指标取决于驱动。运行 `ai-z --debug` 可查看模拟进程、时间线和推理活动。

NVIDIA 驱动提供 NVML 和 CUDA 驱动库。CUDA 矩阵测试还需 cuBLAS 11 或更高版本。其他 CUDA 测试无需 CUDA Toolkit。可选的 AMD SMI 和 ROCm (HIP) 支持详见 [Linux 上的 AMD 显卡](amd-linux.md)。

在 64 位系统上测试 Intel GPU 时，**oneAPI** 列会加载 Level Zero 加载器（Linux 上为 `libze_loader.so.1`，Windows 上为 `ze_loader.dll`），还需兼容的 Intel GPU 驱动。缺少这些组件也能启动程序。Ubuntu 软件包已包含测试内核，无需 oneAPI 工具包。从源码构建时，可用 `-DAI_Z_ENABLE_LEVEL_ZERO=OFF` 禁用 Level Zero 测试和 Sysman 支持。

## 从源码构建 {#build-from-source}

### 在 Linux 上构建 {#linux-build}

在 Linux 上使用内置终端界面构建时，请安装 C++20 编译器、Git、CMake、pkg-config 以及 libcurl 和 nlohmann-json 的开发包。安装可选的 OpenCL 和 Vulkan 头文件后，若有相应运行库，即可使用对应的基准测试。在 Ubuntu 和 Debian 上用以下命令安装依赖。

```sh
sudo apt install build-essential git cmake pkg-config libcurl4-openssl-dev nlohmann-json3-dev opencl-headers ocl-icd-opencl-dev libvulkan-dev
```

然后在 Linux 上构建默认分支。

```sh
git clone https://github.com/ai-z/ai-z.git
cd ai-z
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
./build/ai-z
```

后续指南中使用 `./build/ai-z` 即可继续使用此构建。若不需要 OpenCL 和 Vulkan，可跳过安装相应头文件，并在配置命令中加上 `-DAI_Z_ENABLE_OPENCL=OFF -DAI_Z_ENABLE_VULKAN=OFF`。

如需启用更多编译器警告，请在配置命令中加上 `-DAI_Z_ENABLE_WARNINGS=ON`。

如需在 Linux 上使用 vcpkg，请安装 `curl`、`zip`、`unzip` 和 `tar`。在仓库根目录运行以下命令，使用仓库中的 vcpkg 子模块在单独的目录中构建。

```sh
git submodule update --init vcpkg
./vcpkg/bootstrap-vcpkg.sh
cmake -S . -B build-vcpkg -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build-vcpkg --parallel 4
./build-vcpkg/ai-z
```

### 构建 Debian 软件包 {#build-a-debian-package}

完成 Linux Release 构建后，在仓库根目录运行 CPack。如需兼容 Ubuntu 22.04，请在 22.04 系统或容器中构建和打包。在较新的发行版上构建的软件包可能依赖较新版本的 `libc6` 和 `libstdc++6`。

如果使用 vcpkg 构建，请将 `--config` 的参数改为 `build-vcpkg/CPackConfig.cmake`。

```sh
sudo apt install dpkg-dev
cpack --config build/CPackConfig.cmake -G DEB -B build/deb
```

在本机安装时，请将示例文件名替换为 CPack 输出的文件名。

```sh
sudo apt install ./build/deb/ai-z_0.5.0_amd64.deb
```

### 在 Windows 上构建 {#windows-build}

安装 Visual Studio 2022 并选择“使用 C++ 的桌面开发”工作负载。另需安装 Git、CMake 和 `gui/win/global.json` 指定的 x64 .NET SDK。在开发人员 PowerShell 中运行以下命令。

```powershell
git clone --recurse-submodules https://github.com/ai-z/ai-z.git
cd ai-z
.\vcpkg\bootstrap-vcpkg.bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
.\build\Release\ai-z.exe
```

最后一条命令会在 Windows 11 x64 上打开实验性图形界面。要在终端中查看监控选项，请运行 `.\build\Release\ai-z.exe dmon --help`。要运行基准测试，请运行 `.\build\Release\ai-z.exe benchmark`。
