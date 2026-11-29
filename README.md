# <img src="assets/logo.png" alt="AI-Z Logo" width="32" align="absmiddle"> AI-Z

[![CI](https://github.com/ai-z/ai-z/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci.yml)
[![CI (Linux)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-linux.yml)
[![CI (Windows)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml/badge.svg?branch=master)](https://github.com/ai-z/ai-z/actions/workflows/ci-windows.yml)

Terminal app for real-time monitoring of CPU/NPU/GPU performance timelines and AI related benchmarks. Supports AMD/Intel/NVIDIA. Provides many metrics all in one app to provide a holistic view including PCIE bandwidth, GPU Memory Controller usage, hottest core utilization, disk, network. Benchmarks CUDA, Vulkan, OpenCL and ONNX

| N/GPU   | Linux | Windows |
|-------|:-----:|:-------:|
| NVIDIA | ✓ | ✓ |
| AMD | ✓* | ✓* |
| Intel | ✓* | ✓* |

\* some metrics are missing

<img src="screenshots/timelines01.png" alt="Timeline screenshot" style="max-width: 100%; height: auto;">

## Install
### Ubuntu/Debian
```shell
echo "deb [trusted=yes] https://www.ai-z.org/ stable main" | sudo tee /etc/apt/sources.list.d/ai-z.list
sudo apt update
sudo apt install ai-z
```

### Windows 10/11

Download either the portable ZIP or the installer from the latest GitHub Release:

[Latest GitHub Release](https://github.com/ai-z/ai-z/releases/latest)

Direct downloads (always point at the latest release):

- [Portable ZIP (x64)](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64.zip)
- [Installer (x64)](https://github.com/ai-z/ai-z/releases/latest/download/ai-z-windows-x64-setup.exe)

- Portable: unzip and run `ai-z.exe`
- Installer: run `ai-z-windows-x64-setup.exe`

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
2. Run `ai-z.exe --diag-igcl-full` to verify IGCL is working and see available metrics.

## Per-CPU meters

Press `2` to open Bar View and see an htop-style usage meter for each logical CPU, including SMT threads. Use `PgUp` and `PgDn` when the meters span multiple pages. The **CPU usage** toggle in the **H. Bars** settings controls both the per-CPU meters and the aggregate CPU bar.

## Custom dashboards

Press `4` to open **Custom**. In **Config** (`F4`), press `Tab` until **Custom View** is selected, then use the arrow keys and `Enter` to choose a dashboard. `S` saves the choice. The bundled presets are Compute Grid, GPU Fleet, System Overview, and Compact Meters. If a dashboard is taller than the terminal, use the arrows or `PgUp`/`PgDn` to scroll.

To browse without choosing first, press `4` in **Custom View** to preview the highlighted dashboard. Use `Left`/`Right` to flip through previews, `Esc` to return to the picker without changing your selection, or `Enter` to select the previewed view.

From a monitoring screen, press `5` to cycle through available custom dashboards without changing the saved selection. Press `4` to return to the selected dashboard.

Press `I` in **Custom View** to import. Paste a local file path or a direct HTTPS link to the JSON (for GitHub, use the file's **Raw** link), then press `Enter`. AI-Z validates the definition, saves a local copy, and selects it. It won't contact the URL again when you open the dashboard.

Copy a [sample JSON file](examples/views/) into `views/` next to `config.ini` (`~/.config/ai-z/views/` by default on Linux, `%APPDATA%\ai-z\views\` on Windows). The picker reloads when you open Config. Use the [JSON schema](examples/views/view.schema.json) in an editor, or preview any file without changing your saved choice:

```bash
./build/ai-z --debug --view examples/views/gpu-fleet.json
```

Omit `--debug` for real telemetry. Outside a GPU repeat, `gpu.*` metrics refer to the first adapter. Unsupported readings are shown as `N/A`.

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
sudo apt-get install -y build-essential cmake dpkg-dev libcurl4-openssl-dev nlohmann-json3-dev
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

The TUI application will launch in your terminal. Use:
- Arrow keys or vim-style keys to navigate
- `q` or `Ctrl+C` to quit
- Check the UI for additional keyboard shortcuts
