# Installation

Install the standalone AI-Z app for the terminal dashboard and benchmarks. For numeric telemetry in a Linux script, follow the [Python guide](python.md). You can install both on the same machine.

> **Upgrading from 0.4.0?** Install AI-Z 0.5.0 or later for the new dashboard shortcuts, redesigned Processes page, VRAM benchmarks and coding assistant tools. Check your installed version with `ai-z --version`.

## Ubuntu and Debian

### Ubuntu PPA

To receive updates through APT on x86-64 Ubuntu, use the signed AI-Z PPA.
Check the [published packages](https://launchpad.net/~ai-z/+archive/ubuntu/stable/+packages)
for your release (22.04 Jammy, 24.04 Noble or 26.04 Resolute).

```sh
sudo add-apt-repository ppa:ai-z/stable
sudo apt update
sudo apt install ai-z
ai-z
```

### Standalone Debian package

On x86-64, download the [latest Debian package](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb) and install it with APT. This package is built on Ubuntu 22.04.

```sh
curl -fLO https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb
sudo apt install ./ai-z-linux-amd64.deb
ai-z
```

### Install from the APT repository

For updates through APT, the project also hosts an **unsigned repository**. The `trusted=yes` option bypasses package authentication for this source. Only use this method if you trust the repository.

```sh
echo "deb [trusted=yes] https://www.ai-z.org/ stable main" | sudo tee /etc/apt/sources.list.d/ai-z.list
sudo apt update
sudo apt install ai-z
```

## Windows

On Windows 10 or 11 x64, choose the [installer](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe) or [portable ZIP](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip). Extract the ZIP before running the portable version. In PowerShell, from the folder containing the executable, run

```powershell
.\ai-z.exe
```

Use `.\ai-z.exe` in place of `ai-z` in the guides if the executable is outside your PATH.

## First launch

Run `ai-z --version` and `ai-z --hardware` to check the installation. Then start `ai-z` and leave it open for a few samples. The available readings depend on your drivers. Try `ai-z --debug` to see simulated processes, timelines and inference.

For NVIDIA, the installed driver supplies NVML and the CUDA driver library. AI-Z can run its CUDA tests without the CUDA Toolkit. See [AMD on Linux](amd-linux.md) for optional AMD SMI and HIP support. On Windows, `ai-z --diag-igcl-full` helps diagnose missing Intel graphics readings.

## Build from source

For a Linux build with the bundled terminal UI, install the compiler and development headers, then build the default branch. The OpenCL and Vulkan headers enable the corresponding benchmarks when the runtime is available.

```sh
sudo apt install build-essential git cmake pkg-config libcurl4-openssl-dev nlohmann-json3-dev opencl-headers ocl-icd-opencl-dev libvulkan-dev
git clone https://github.com/ai-z/ai-z.git
cd ai-z
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
./build/ai-z
```

Use `./build/ai-z` in the rest of these guides to stay on this build. To omit OpenCL and Vulkan, skip their headers and add `-DAI_Z_ENABLE_OPENCL=OFF -DAI_Z_ENABLE_VULKAN=OFF` to the configure command.

On Windows use Visual Studio 2022 with Desktop development with C++, Git and CMake. In a Developer PowerShell window, run

```powershell
git clone --recurse-submodules https://github.com/ai-z/ai-z.git
cd ai-z
.\vcpkg\bootstrap-vcpkg.bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake -DBUILD_TESTING=OFF
cmake --build build --parallel 4 --config Release
.\build\Release\ai-z.exe
```
