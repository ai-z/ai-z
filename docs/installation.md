# Installation

Install AI-Z for hardware monitoring and benchmarks. For numeric telemetry in a Linux script, follow the [Python guide](python.md). You can install both on the same machine.

> **Upgrading from 0.4.0?** Install AI-Z 0.5.0 or later for the new dashboard shortcuts, redesigned Processes page, VRAM benchmarks and coding assistant tools. On Linux, check your installed version with `ai-z --version`.

## Ubuntu and Debian

### Ubuntu PPA

Use the [signed AI-Z PPA](https://launchpad.net/~ai-z/+archive/ubuntu/stable/+packages) to get updates through APT on **x86-64 Ubuntu**. It supports 22.04 LTS (Jammy), 24.04 LTS (Noble) and 26.04 LTS (Resolute).

> **Switching from the old unsigned repository?** Run `sudoedit /etc/apt/sources.list.d/ai-z.list` and add `#` at the start of the line containing `https://www.ai-z.org/`. Save the file before adding the PPA.

```sh
sudo add-apt-repository ppa:ai-z/stable
sudo apt update
sudo apt install ai-z
```

If Ubuntu can't find `add-apt-repository`, run `sudo apt install software-properties-common` and retry the commands above.

### Standalone Debian package

For **x86-64 Debian** or a standalone install on Ubuntu, download the [latest .deb package](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb) and install it with APT. The package is built on Ubuntu 22.04.

```sh
curl -fLO https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb
sudo apt install ./ai-z-linux-amd64.deb
```

To update a standalone installation, repeat these commands when a new release is available.

## Portable Linux

On **x86-64 Linux**, you can run AI-Z from a folder without a package manager or administrator access. This works across distributions that provide glibc 2.34 or newer and the GCC 12 runtime libraries or newer.

Download `ai-z-linux-amd64.tar.gz` under **Assets** on the [latest release](https://github.com/ai-z/ai-z/releases/latest). In the download directory, run

```sh
tar -xzf ai-z-linux-amd64.tar.gz
./ai-z-linux-amd64/ai-z
```

If you see a missing library error, check for `libstdc++.so.6` with `GLIBCXX_3.4.30` and `libgcc_s.so.1`. GPU metrics and benchmarks use the drivers installed on your system. For older releases without a portable archive or distributions that use musl, see [Build from source](#build-from-source).

To run `ai-z` from any directory, install it on your `PATH`. Keep `ai-z-probe` beside it if the archive includes the helper. AI-Z uses it to isolate NVML and legacy ROCm SMI calls. For `~/.local/bin`, run

```sh
install -Dm755 ai-z-linux-amd64/ai-z "$HOME/.local/bin/ai-z"
if [ -f ai-z-linux-amd64/ai-z-probe ]; then
    install -Dm755 ai-z-linux-amd64/ai-z-probe "$HOME/.local/bin/ai-z-probe"
fi
```

When updating, copy both files from the same archive. If you link `aiz-core` into your own program, put the matching helper beside your executable or set `AI_Z_PROBE_PATH` to its absolute path.

## Windows

AI-Z requires Windows 11 x64 (build 22000 or later). Choose the [installer](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe) or [portable ZIP](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip). Extract the ZIP before running the portable version.

To install with WinGet, run

```powershell
winget install --id AI-Z.AI-Z --exact --source winget
```

WinGet updates go through review. If you need the latest version, use the GitHub downloads above.

Starting with version 0.5.1, running `ai-z` opens the **experimental desktop GUI**. Its interface and features are still under development. You can also launch it from the Start menu. The two terminal commands are `ai-z dmon` and `ai-z benchmark`. They use the same options and output as on Linux. From an extracted ZIP, run

```powershell
.\ai-z.exe dmon -c 2 -d 0.5 --csv
.\ai-z.exe benchmark
```

Use `.\ai-z.exe` in place of `ai-z` in the guides if the executable is outside your PATH.

## First launch

On Linux, run `ai-z --version` and `ai-z --hardware` to check the installation. Then start `ai-z` and leave it open for a few samples. The available readings depend on your drivers. Try `ai-z --debug` to see simulated processes, timelines and inference.

For NVIDIA, the installed driver supplies NVML and the CUDA driver library. The CUDA matrix rows also need cuBLAS 11 or later. The other CUDA tests run without the CUDA Toolkit. See [AMD on Linux](amd-linux.md) for optional AMD SMI and ROCm (HIP) support.

For Intel GPU benchmarks on 64-bit systems, the **oneAPI** column loads the Level Zero loader (`libze_loader.so.1` on Linux or `ze_loader.dll` on Windows) and requires a compatible Intel GPU driver. The program starts without them. The Ubuntu packages include the benchmark kernels and require no oneAPI toolkit. A source build can disable Level Zero benchmarks and Sysman support with `-DAI_Z_ENABLE_LEVEL_ZERO=OFF`.

## Build from source

### Linux build

For a Linux build with the bundled terminal UI, install a C++20 compiler, Git, CMake, pkg-config and the development packages for libcurl and nlohmann-json. The optional OpenCL and Vulkan headers enable the corresponding benchmarks when the runtime is available. On Ubuntu and Debian, install the dependencies with

```sh
sudo apt install build-essential git cmake pkg-config libcurl4-openssl-dev nlohmann-json3-dev opencl-headers ocl-icd-opencl-dev libvulkan-dev
```

Then build the default branch on Linux.

```sh
git clone https://github.com/ai-z/ai-z.git
cd ai-z
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
./build/ai-z
```

Use `./build/ai-z` in the rest of these guides to stay on this build. To omit OpenCL and Vulkan, skip their headers and add `-DAI_Z_ENABLE_OPENCL=OFF -DAI_Z_ENABLE_VULKAN=OFF` to the configure command.

For extra compiler warnings, add `-DAI_Z_ENABLE_WARNINGS=ON` to the configure command.

To use vcpkg on Linux, install `curl`, `zip`, `unzip` and `tar`. From the repository root, build with the bundled vcpkg submodule in a separate directory.

```sh
git submodule update --init vcpkg
./vcpkg/bootstrap-vcpkg.sh
cmake -S . -B build-vcpkg -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build-vcpkg --parallel 4
./build-vcpkg/ai-z
```

### Build a Debian package

After the Linux Release build, run CPack from the repository root. For Ubuntu 22.04 compatibility, build and package on 22.04 or in a 22.04 container. Packages built on newer distributions may require newer versions of `libc6` and `libstdc++6`.

For the vcpkg build, pass `build-vcpkg/CPackConfig.cmake` to `--config`.

```sh
sudo apt install dpkg-dev
cpack --config build/CPackConfig.cmake -G DEB -B build/deb
```

To install locally, replace the example filename with the one CPack printed.

```sh
sudo apt install ./build/deb/ai-z_0.5.0_amd64.deb
```

### Windows build

Install Visual Studio 2022 with **Desktop development with C++**, Git, CMake and the x64 .NET SDK pinned in `gui/win/global.json`. Open Developer PowerShell and run the following commands.

```powershell
git clone --recurse-submodules https://github.com/ai-z/ai-z.git
cd ai-z
.\vcpkg\bootstrap-vcpkg.bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
.\build\Release\ai-z.exe
```

The last command opens the experimental GUI on Windows 11 x64. Run `.\build\Release\ai-z.exe dmon --help` for monitoring options or `.\build\Release\ai-z.exe benchmark` to run the benchmarks in the terminal.
