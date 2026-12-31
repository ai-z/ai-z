# AI-Z contributor guide

## Build and test

Run commands from the repository root. Reuse an existing CMake build directory with a compatible cache; substitute its path for `build` below. Use a separate directory if you need to change the generator or toolchain.

```sh
cmake --build build --parallel 4 --config Release
ctest --test-dir build -C Release --output-on-failure
```

For a fresh Linux CLI build with bundled FTXUI, install a C++20 toolchain, CMake, and the development packages for libcurl and nlohmann-json (`build-essential`, `cmake`, `libcurl4-openssl-dev`, and `nlohmann-json3-dev` on Debian/Ubuntu). No GPU SDK or vcpkg is needed for this baseline:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DAI_Z_BUILD_CLI=ON -DAI_Z_TEST_BACKEND=minitest \
  -DAI_Z_ENABLE_OPENCL=OFF -DAI_Z_ENABLE_VULKAN=OFF
```

Then run the build and test commands above. For OpenCL or Vulkan changes, enable the relevant backend; see the dependency and configure steps in [Linux CI](.github/workflows/ci-linux.yml). For Windows, follow [Windows CI](.github/workflows/ci-windows.yml) (Visual Studio 2022 x64 and vcpkg).

- `AI_Z_TEST_BACKEND=minitest` needs no Catch2 download. Write tests using [`tests/test_framework.h`](tests/test_framework.h) so they run with either backend. CTest registers the minitest suite as `ai-z-tests` and adds separate CLI, driver fixture and platform tests where applicable. Use `ctest --test-dir build -C Release -N` to list them.
- With CMake 3.21 or newer, `cmake --preset minimal-cli` and `cmake --preset core-only` configure warning-enabled Release builds without optional backends. Build and test `build/minimal-cli` or `build/core-only` with the commands above. Run `python3 -B packaging/test_release.py` for offline release workflow checks.
- Linux CLI and Python builds ship `ai-z-probe` next to the executable or extension. Keep them together when staging builds. A separate C++ consumer can set `AI_Z_PROBE_PATH` to the absolute path of the matching helper.
- On Linux, keep `AI_Z_BUILD_CLI=ON` for CLI and dashboard tests. Validate a preset with `./build/ai-z --check-view examples/views/dmon.json` and preview it in a terminal with `--debug --view`. Use `./build/ai-z --snapshot` for the separate JSON export.
- Check `./build/ai-z dmon --help` without a GPU. On a GPU host, `./build/ai-z dmon -c 2 -d 0.5 --csv` exercises two sampling rounds and exits. For benchmark changes, `./build/ai-z benchmark` runs the full suite with progress on stderr and the F3 results table on stdout.

### Experimental Linux desktop app

The optional Rust frontend in [gui/linux/](gui/linux/) uses GTK 4.14 and libadwaita 1.5 or newer. On Ubuntu 24.04, add `pkg-config`, `libgtk-4-dev`, `libadwaita-1-dev` and `libgtk-4-bin` to the Linux build dependencies above. Use a recent stable Rust toolchain with Cargo (tested with Rust 1.92). The first build downloads the crates pinned in `gui/linux/Cargo.lock`.

```sh
cmake -S . -B build -DAI_Z_BUILD_LINUX_GUI=ON -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON -DAI_Z_TEST_BACKEND=minitest
cmake --build build --parallel 4 --config Release
ctest --test-dir build -C Release --output-on-failure
./build/ai-z-gui
```

Use `./build/ai-z-gui --debug` for simulated dashboards. Running benchmarks still uses real hardware. The GUI shares settings, dashboard definitions and collectors with `ai-z`. Keep `ai-z-probe` beside the binary when staging it. For a GUI-only build, set `AI_Z_BUILD_CLI=OFF` and `AI_Z_BUILD_SDK=OFF`.

The sidebar menu's **Appearance** section offers **System** (the default), **Light** and **Dark**. The GUI saves this preference in `gui-appearance` in the AI-Z config directory, independently of the terminal palette.

In live mode, open **LLM** (6) or **Memory Map** (7) and choose **Connect to server**. Enter a trusted HTTP or HTTPS base URL without credentials, query or fragment. **Test** checks for supported telemetry without changing settings. **Save and Connect** checks the address, saves it in `gui-servers.json` and sets the single manual endpoint shared with the terminal in `config.ini`. Use the server menu to switch profiles, edit or forget an address, or disconnect. Local discovery and log monitoring remain available through **Configure** (V). The client reads telemetry only and sends no prompts.

With `gtk4-broadwayd` installed, CTest registers `ai-z-linux-gui`. It runs `--ui-smoke` on a private display with temporary settings, exercises navigation and chart inspection, and leaves benchmarks idle. Set `AI_Z_GUI_CAPTURE_DIR` to an existing absolute directory for PNG captures. Check Rust changes with `cargo fmt --manifest-path gui/linux/Cargo.toml --check` and `cargo clippy --release --locked --manifest-path gui/linux/Cargo.toml --target-dir build/linux-cargo -- -D warnings`.

### Experimental Windows 11 desktop app

Install the x64 .NET SDK pinned by `gui/win/global.json`. From a configured x64 Windows build with the vcpkg dependencies available, run:

```powershell
cmake -S . -B build -DAI_Z_BUILD_WIN_GUI=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\ai-z.exe
```

Use the [Linux screenshot gallery](screenshots/linux-reference/README.md) for side-by-side review on Windows. The folder contains both themes for all eleven pages and PowerShell commands for local Windows captures. The desktop page models and server profile handling live in [gui/desktop/](gui/desktop/).

For an interactive smoke test, launch `Aiz.Gui.exe --ui-smoke` from the publish folder and check its exit code. This exercises navigation, a 1,000-row process table, selection, scrolling and theme changes. The CTest GUI smoke test runs without a desktop session. On a Windows desktop, `./tools/test-windows-gui.ps1 -PublishDir build/Release/gui` measures startup, visible and minimized overhead, and a 30-minute soak.

The desktop smoke test also checks column resizing, chart inspection and benchmark results. Set `AI_Z_GUI_TEST_REPORT` to a saved AI-Z HTML report to test that report. Set `AI_Z_GUI_TEST_SCREENSHOT` to a PNG path to capture its rendered results. For a live inference check, set `AI_Z_GUI_TEST_ENDPOINT` to a local llama.cpp server actively generating tokens. The soak script accepts `-RestoreCycles` and `-MinimizedSeconds` for lifecycle testing.

Run `packaging/windows/test-portable.ps1 -Archive <zip> -Destination <new-directory>` on the finished Windows package. It checks the Explorer-compatible ZIP layout, extracts the archive and launches the GUI smoke test and CLI from the extracted folder.

`AI_Z_BUILD_CLI=OFF` also supports GUI-only builds. The managed project lives in `gui/win/`. The Windows dispatcher in `src/aiz/platform/windows/app_windows.cpp` opens the GUI for bare `ai-z` and exposes only `dmon` and `benchmark` in the terminal. The C ABI in `src/aiz/winbridge/` connects it to the existing collectors. Stage the whole `build/Release/gui/` directory when packaging the unpackaged app.

## Code map and conventions

- `aiz-core` is shared by the FTXUI executable and the Linux [Python bindings](python/). Public headers are in [`include/aiz/`](include/aiz/); update [`aiz.h`](include/aiz/aiz.h) when intentionally expanding the umbrella API.
- Look under [`src/aiz/`](src/aiz/) for collectors (`metrics/`), platform code (`platform/linux/` and `platform/windows/`), benchmarks (`bench/`), runtime loaders (`dyn/`), headless JSON (`snapshot/`), and the terminal UI (`tui/`).
- CLI dispatch starts in [`app.cpp`](src/aiz/app.cpp). [`cli_help.h`](src/aiz/cli_help.h) feeds both `--help` and F1. [`dmon.cpp`](src/aiz/dmon.cpp) owns subcommand help. [`ncurses_bench_rows.cpp`](src/aiz/tui/ncurses_bench_rows.cpp) runs `--benchmark` using the shared [table renderer](src/aiz/tui/tui_benchmarks.cpp).
- CMake embeds [`skills/ai-z/SKILL.md`](skills/ai-z/SKILL.md) in the CLI. Rebuild and check `./build/ai-z --agent guide` after editing it.
- Preserve runtime loading of vendor libraries (`dlopen` / `LoadLibrary`). Use `AI_Z_PLATFORM_LINUX` and `AI_Z_PLATFORM_WINDOWS` for platform-specific code. Check [`CMakeLists.txt`](CMakeLists.txt) for source registration, optional SDKs, and release version selection.
- Keep dashboard documentation in the [website guide](docs/custom-views/index.md) and out of the README. For published guides, update the matching `docs/zh-CN/` and `docs/ja/` pages. Follow the [translation checks](docs/site/README.md#translating-the-documentation) to review translations and refresh `sources.json`.

## Task guides

- [Author or troubleshoot dashboard JSON](.github/skills/ai-z-custom-views/SKILL.md).
- [Add or expose a telemetry metric](.github/skills/ai-z-telemetry/SKILL.md).
