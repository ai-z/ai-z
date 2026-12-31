# <img src="assets/logo.png" alt="AI-Z Logo" width="32" align="absmiddle"> AI-Z

[![CI](https://github.com/ai-z/ai-z/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci.yml)
[![CI (Linux)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml)
[![CI (Windows)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml)

AI-Z monitors CPU, NPU and GPU performance in real time and runs AI benchmarks. It offers a Linux terminal dashboard and experimental desktop apps for Linux and Windows 11. Supports AMD/Intel/NVIDIA. Provides many metrics all in one app to provide a holistic view including PCIE bandwidth, GPU Memory Controller usage, hottest core utilization, disk, network. Benchmarks CUDA, Vulkan, OpenCL and ONNX

| N/GPU   | Linux | Windows |
|-------|:-----:|:-------:|
| [NVIDIA](https://www.ai-z.org/docs/gpus/nvidia/) | ✓ | ✓ |
| [AMD](https://www.ai-z.org/docs/gpus/amd/) | ✓ | ✓ |
| [Intel](https://www.ai-z.org/docs/gpus/intel/) | ✓ | ✓ |

<img src="screenshots/ai-z.gif" alt="AI-Z showing GPU and CPU activity in Timelines, DMON readings with column settings on the left, and completed CUDA, Vulkan and OpenCL benchmarks" style="max-width: 100%; height: auto;">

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

### Linux desktop app (experimental)

The [GTK 4 desktop app](screenshots/linux-gui.png) is a work in progress. To try it, [build from source](AGENTS.md#experimental-linux-desktop-app) with `AI_Z_BUILD_LINUX_GUI=ON` and run `./build/ai-z-gui`. The default Linux build still opens the terminal dashboard with `ai-z`.

### Windows 11 x64

AI-Z requires Windows 11 x64 (build 22000 or later). To install with WinGet, run

```powershell
winget install --id AI-Z.AI-Z --exact --source winget
```

WinGet can lag behind GitHub releases during review. For the latest version, download the [installer](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe) or [portable ZIP](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip). To try changes before release, use the ZIP artifact from a successful [Windows CI run](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml).

Starting with 0.5.1, `ai-z` opens the **experimental GUI**. The development build starts on **System Overview**. The sidebar shows the dashboard shortcuts. Open **Config** (F4) to switch themes, or **Hardware** (F2) for the component inventory. **GPU details** opens the Windows adapter inspector.

In **LLM** (6) and **Memory Map** (7), choose **Connect to server** and enter a trusted HTTP or HTTPS base URL. **Test** checks telemetry without saving anything. **Save and Connect** saves the profile and activates it. **Configure** accepts a local server log and optional counter names. Server discovery is Linux-only.

The two terminal commands use the same options and output as on Linux. For the portable version, extract the entire ZIP and run these commands in PowerShell from the extracted folder.

```powershell
.\ai-z.exe dmon -c 2 -d 0.5 --csv
.\ai-z.exe benchmark
```
