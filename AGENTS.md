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

- `AI_Z_TEST_BACKEND=minitest` needs no Catch2 download. Write tests using [`tests/test_framework.h`](tests/test_framework.h) so they run with either backend. The minitest configuration registers one CTest test, `ai-z-tests`.
- `AI_Z_BUILD_CLI=OFF` excludes dashboard and TUI tests. For dashboard changes, keep the CLI enabled. Smoke-test with `./build/ai-z --debug --view examples/views/gpu-fleet.json` in a terminal; `./build/ai-z --snapshot` exercises the separate headless export.

## Code map and conventions

- `aiz-core` is shared by the FTXUI executable and the Linux [Python bindings](python/). Public headers are in [`include/aiz/`](include/aiz/); update [`aiz.h`](include/aiz/aiz.h) when intentionally expanding the umbrella API.
- Look under [`src/aiz/`](src/aiz/) for collectors (`metrics/`), platform code (`platform/linux/` and `platform/windows/`), benchmarks (`bench/`), runtime loaders (`dyn/`), headless JSON (`snapshot/`), and the terminal UI (`tui/`).
- Preserve runtime loading of vendor libraries (`dlopen` / `LoadLibrary`). Use `AI_Z_PLATFORM_LINUX` and `AI_Z_PLATFORM_WINDOWS` for platform-specific code. Check [`CMakeLists.txt`](CMakeLists.txt) for source registration, optional SDKs, and release version selection.
- Put user-facing dashboard documentation in the [website guide](docs/custom-views/index.md), not the README.

## Task guides

- [Author or troubleshoot dashboard JSON](.github/skills/ai-z-custom-views/SKILL.md).
- [Add or expose a telemetry metric](.github/skills/ai-z-telemetry/SKILL.md).
