# <img src="assets/logo.png" alt="AI-Z Logo" width="32" align="absmiddle"> AI-Z

[![CI](https://github.com/ai-z/ai-z/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci.yml)
[![CI (Linux)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml)
[![CI (Windows)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml)

AI-Z provides a Linux terminal dashboard and an experimental Windows 11 desktop app for real-time monitoring of CPU/NPU/GPU performance timelines and AI related benchmarks. Supports AMD/Intel/NVIDIA. Provides many metrics all in one app to provide a holistic view including PCIE bandwidth, GPU Memory Controller usage, hottest core utilization, disk, network. Benchmarks CUDA, Vulkan, OpenCL and ONNX

| N/GPU   | Linux | Windows |
|-------|:-----:|:-------:|
| NVIDIA | ✓ | ✓ |
| AMD | ✓* | ✓* |
| Intel | ✓* | ✓* |

\* some metrics are missing

<img src="screenshots/ai-z.gif" alt="AI-Z cycling through GPU Fleet monitoring, benchmark results, and hardware specifications" style="max-width: 100%; height: auto;">

## Install

### Ubuntu (x86-64)

On Ubuntu 22.04, 24.04 or 26.04 LTS, use the [signed AI-Z PPA](https://launchpad.net/~ai-z/+archive/ubuntu/stable) to get updates through APT. If you used the old ai-z.org repository, [disable it first](https://www.ai-z.org/docs/installation/#ubuntu-ppa).

```sh
sudo add-apt-repository ppa:ai-z/stable
sudo apt update
sudo apt install ai-z
```

Run `ai-z` to open the dashboard.

### Debian (x86-64)

Download the [latest .deb package](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-linux-amd64.deb) and run this command from the download directory.

```sh
sudo apt install ./ai-z-linux-amd64.deb
```

### Portable Linux (x86-64)

To run AI-Z without a package manager or `sudo`, download `ai-z-linux-amd64.tar.gz` from the [latest release](https://github.com/ai-z/ai-z/releases/latest) and open a terminal in the download directory.

```sh
tar -xzf ai-z-linux-amd64.tar.gz
./ai-z-linux-amd64/ai-z
```

Requires glibc 2.34 or newer and the GCC 12 runtime libraries or newer. See [Linux compatibility and setup](https://www.ai-z.org/docs/installation/#portable-linux).

### Windows 11 x64

The GUI and both terminal commands require Windows 11 x64 (build 22000 or later). For released builds, download the portable ZIP or installer from GitHub. To try the experimental GUI before its first release, download the ZIP artifact from a successful [Windows CI run](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml).

[Latest GitHub Release](https://github.com/ai-z/ai-z/releases/latest)

Direct downloads (always point at the latest release):

- [Portable ZIP (x64)](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip)
- [Installer (x64)](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe)

- Portable on Windows 11 x64: extract the entire ZIP and run `ai-z.exe` to open the **experimental GUI**. Its interface and features are still under development.
- Installer: run `ai-z-windows-x64-setup.exe`

In a Windows 11 terminal, the preview's `ai-z` opens the GUI and returns to the prompt. The two terminal commands use the same options and output as on Linux. From the extracted folder in PowerShell, run:

```powershell
.\ai-z.exe dmon -c 2 -d 0.5 --csv
.\ai-z.exe benchmark
```

#### Intel GPU metrics

On Intel Arc/Iris GPUs, metrics are queried via Intel Graphics Control Library (IGCL) and Windows D3DKMT API:

**Supported metrics:**
- Temperature (°C)
- Power draw (W) - via D3DKMT
- GPU utilization (%)
- GPU/Memory clock speed (MHz)
- Fan speed (RPM)
- VRAM temperature (°C)
- Throttle state (power/thermal limiting)

**Known limitations:**
- **PCIe link info**: The IGCL `ctlPciGetState()` API may return error `0x40000019` on some systems. This is a [known Intel issue](https://github.com/intel/drivers.gpu.control-library/issues/115). The app attempts to fall back to Windows SetupAPI, but some Intel drivers don't report accurate PCIe link speed/width.
- If you see `PCIE:--` in the UI, this is expected on affected systems.

**Troubleshooting:**
1. Update to the latest Intel GPU driver.
2. Run `ai-z dmon -s uciq -c 3` to inspect the counters available from your Intel driver.

## Linux terminal dashboard

Press `4` and select [H. Bars](docs/monitoring.md#compare-live-bars-and-timelines) to see an htop-style usage meter for each logical CPU, including SMT threads. Use `PgUp` and `PgDn` when the meters span multiple pages. The **CPU usage** toggle in the **H. Bars** settings controls both the per-CPU meters and the aggregate CPU bar.

## Build

### Linux

```bash
sudo apt-get install -y build-essential cmake ninja-build pkg-config git
git clone https://github.com/microsoft/vcpkg.git
./vcpkg/bootstrap-vcpkg.sh
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=./vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build -j
./build/ai-z
```

Optional (developer): enable extra compiler warnings:

```bash
cmake -S . -B build -DAI_Z_ENABLE_WARNINGS=ON
cmake --build build -j
```

### Build a `.deb`

Prereqs:

```bash
sudo apt-get install -y build-essential cmake dpkg-dev
```

Build + package:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cpack --config build/CPackConfig.cmake -G DEB
```

Note: If you want the resulting `.deb` to install on Ubuntu 22.04, build the
package on Ubuntu 22.04 (or in a 22.04 container/chroot). Building on newer
distros (e.g. 24.04+) will produce a package that depends on newer `libc6` and
`libstdc++6` versions and will not be installable on 22.04.

This produces something like `ai-z_0.1.0_amd64.deb` in the build directory.

### Install locally

For local installs (or downloading from a release page), users can install via apt:

```bash
sudo apt install ./ai-z_0.1.0_amd64.deb
```

### Windows

**Prerequisites:**
- The x64 .NET SDK pinned in `gui/win/global.json` for the experimental GUI
- Visual Studio 2022 with C++ development tools
- CMake 3.16+
- Git

**Build:**

1. Clone the vcpkg package manager and bootstrap it:

```powershell
git clone https://github.com/microsoft/vcpkg.git
.\vcpkg\bootstrap-vcpkg.bat
```

3. Configure and build ai-z with Visual Studio:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=.\vcpkg\scripts\buildsystems\vcpkg.cmake
cmake --build build --config Release
```

**Run:**

```powershell
.\build\Release\ai-z.exe
```

This launches the experimental GUI on Windows 11 x64. Use `.\build\Release\ai-z.exe dmon --help` to list monitoring options or `.\build\Release\ai-z.exe benchmark` to run the benchmark suite in the terminal.
