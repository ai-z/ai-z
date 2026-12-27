# <img src="assets/logo.png" alt="AI-Z Logo" width="32" align="absmiddle"> AI-Z

[![CI](https://github.com/ai-z/ai-z/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci.yml)
[![CI (Linux)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml)
[![CI (Windows)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml)

AI-Z provides a Linux terminal dashboard and an experimental Windows 11 desktop app for real-time monitoring of CPU/NPU/GPU performance timelines and AI related benchmarks. Supports AMD/Intel/NVIDIA. Provides many metrics all in one app to provide a holistic view including PCIE bandwidth, GPU Memory Controller usage, hottest core utilization, disk, network. Benchmarks CUDA, Vulkan, OpenCL and ONNX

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
