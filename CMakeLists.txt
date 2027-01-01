cmake_minimum_required(VERSION 3.16)

# Versioning
#
# - Release builds should pass an explicit override (e.g. from a tag).
# - Developer builds can pick up a newer git tag (vX.Y.Z) when available.
# - An older tag must not roll back the version while preparing a release.
set(AI_Z_VERSION_FALLBACK "0.5.1")
set(AI_Z_VERSION_OVERRIDE "" CACHE STRING "Override ai-z version (e.g. 0.1.18)")
option(AI_Z_VERSION_FROM_GIT "Derive version from git tags (vX.Y.Z) when available" ON)

set(AI_Z_VERSION "${AI_Z_VERSION_FALLBACK}")
if (AI_Z_VERSION_OVERRIDE)
  set(AI_Z_VERSION "${AI_Z_VERSION_OVERRIDE}")
elseif (AI_Z_VERSION_FROM_GIT)
  find_package(Git QUIET)
  if (GIT_FOUND AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/.git")
    execute_process(
      COMMAND "${GIT_EXECUTABLE}" describe --tags --match "v[0-9]*" --abbrev=0
      WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
      OUTPUT_VARIABLE AI_Z_GIT_TAG
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
    )
    if (AI_Z_GIT_TAG MATCHES "^v([0-9]+\\.[0-9]+\\.[0-9]+)")
      if (CMAKE_MATCH_1 VERSION_GREATER AI_Z_VERSION)
        set(AI_Z_VERSION "${CMAKE_MATCH_1}")
      endif()
    endif()
  endif()
endif()

project(ai-z VERSION ${AI_Z_VERSION} LANGUAGES C CXX)

# FTXUI dependency
#
# - Preferred (offline-friendly): bundled source under third_party/ftxui
# - Otherwise: a system/vcpkg-provided ftxui CONFIG package

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Platform check
if (NOT CMAKE_SYSTEM_NAME MATCHES "Linux|Windows")
  message(FATAL_ERROR "ai-z supports Linux and Windows only")
endif()

# Platform detection
set(AI_Z_PLATFORM_LINUX OFF)
set(AI_Z_PLATFORM_WINDOWS OFF)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(AI_Z_PLATFORM_LINUX ON)
elseif (WIN32)
  set(AI_Z_PLATFORM_WINDOWS ON)
  # Keep the Windows SDK from rewriting standard C++ min/max calls.
  add_compile_definitions(NOMINMAX)
endif()

# Backend defaults
#
# These backends are runtime-loaded, but building the benchmarks requires headers.
# Default them to ON for a better out-of-box experience; the configure step will
# automatically disable them (with a warning) if headers aren't available.
set(AI_Z_ENABLE_OPENCL_DEFAULT ON)
set(AI_Z_ENABLE_VULKAN_DEFAULT ON)

option(AI_Z_ENABLE_NVML "Enable NVIDIA NVML backend" ON)
option(AI_Z_ENABLE_CUDA "Enable CUDA benchmarks/backends" ON)
option(AI_Z_ENABLE_OPENCL "Enable OpenCL benchmarks/backends" ${AI_Z_ENABLE_OPENCL_DEFAULT})
option(AI_Z_ENABLE_VULKAN "Enable Vulkan benchmarks/backends" ${AI_Z_ENABLE_VULKAN_DEFAULT})
option(AI_Z_ENABLE_HIP "Enable runtime-loaded ROCm (HIP) benchmarks on Linux" ${AI_Z_PLATFORM_LINUX})
option(AI_Z_ENABLE_LEVEL_ZERO "Enable Intel Level Zero backend" ON)
if (AI_Z_ENABLE_LIBTORCH OR AI_Z_ENABLE_SYCL)
  message(DEPRECATION "AI_Z_ENABLE_LIBTORCH and AI_Z_ENABLE_SYCL are ignored. No benchmarks implement these backends.")
endif()
option(AI_Z_ENABLE_WARNINGS "Enable -Wall/-Wextra style warnings" OFF)
option(AI_Z_BUILD_SDK "Build the C++20 sampling and benchmark SDK" ON)
option(AI_Z_BUILD_CLI "Build the ai-z CLI executable (requires FTXUI)" ON)
set(AI_Z_WINDOWS_X64 OFF)
if (AI_Z_PLATFORM_WINDOWS AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND
    NOT CMAKE_VS_PLATFORM_NAME MATCHES "^ARM" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
  set(AI_Z_WINDOWS_X64 ON)
endif()
include(CMakeDependentOption)
cmake_dependent_option(AI_Z_BUILD_WIN_GUI "Build the experimental Windows 11 x64 desktop app"
  "${AI_Z_BUILD_CLI}" "AI_Z_WINDOWS_X64" OFF)
cmake_dependent_option(AI_Z_BUILD_LINUX_GUI "Build the experimental Linux GTK 4 desktop app" OFF "AI_Z_PLATFORM_LINUX" OFF)
option(AI_Z_USE_BUNDLED_FTXUI "Use bundled FTXUI from third_party/ftxui when available" ON)

# Optional: ONNX Runtime headers.
# ai-z runtime-loads libonnxruntime via dlopen(), but a real ORT model-execution
# benchmark needs the C API header to safely call the function table.
set(AI_Z_ONNXRUNTIME_ROOT "" CACHE PATH "ONNX Runtime root (contains include/ and lib/) for enabling real ORT benchmarks")

# Optional: AMD ADLX headers (official AMD SDK).
# ai-z runtime-loads amdadlx64.dll, but compiling the interface calls needs headers.
set(AI_Z_ADLX_ROOT "" CACHE PATH "ADLX SDK root (contains SDK/Include) for enabling ADLX integration")

# Optional: Intel IGCL headers + C API wrapper sources.
# IGCL runtime DLL is shipped with Intel graphics drivers on supported systems.
# We keep this optional so builds work without Intel SDK bits.
set(AI_Z_IGCL_ROOT "" CACHE PATH "IGCL SDK root (contains igcl_api.h and cApiWrapper.cpp) for enabling Intel telemetry")

set(AI_Z_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/include/aiz/version.h.in
  ${AI_Z_GENERATED_DIR}/aiz/version.h
  @ONLY
)

include(CTest)

# Core library sources (shared between CLI app and Python bindings)
# Excludes main.cpp and TUI sources which are app-specific
set(AI_Z_CORE_SOURCES
  src/aiz/i18n.cpp
  src/aiz/config/config.cpp
  src/aiz/platform/atomic_file.cpp
  src/aiz/dyn/cuda.cpp
  src/aiz/dyn/onnxruntime.cpp
  src/aiz/hw/amd_specs.cpp
  src/aiz/hw/nvidia_specs.cpp
  src/aiz/hw/hardware_summary.cpp
  src/aiz/metrics/cpu_usage.cpp
  src/aiz/metrics/cpu_random.cpp
  src/aiz/metrics/disk_bandwidth.cpp
  src/aiz/metrics/network_bandwidth.cpp
  src/aiz/metrics/timeline.cpp
  src/aiz/metrics/nvidia_nvml.cpp
  src/aiz/metrics/nvidia_counters.cpp
  src/aiz/metrics/amd_adlx.cpp
  src/aiz/metrics/intel_igcl.cpp
  src/aiz/metrics/intel_level_zero.cpp
  src/aiz/metrics/gpu_usage.cpp
  src/aiz/metrics/pcie_stub.cpp
  src/aiz/metrics/ram_usage.cpp
  src/aiz/metrics/process_list.cpp
  src/aiz/metrics/npu_info.cpp
  src/aiz/bench/bench_stub.cpp
  src/aiz/bench/gpu_benchmarks.cpp
  src/aiz/bench/llm_suites.cpp
  src/aiz/bench/llm_streaming.cpp
  src/aiz/bench/llm_decoder.cpp
  src/aiz/bench/gpu_devices.cpp
  src/aiz/bench/report.cpp
  src/aiz/bench/pcie_bandwidth_cuda_pergpu.cpp
  src/aiz/bench/onnxruntime_bench.cpp
  src/aiz/bench/npu_bench.cpp
  src/aiz/metrics/gpu_reader.cpp
  src/aiz/metrics/gpu_sampler.cpp
  src/aiz/metrics/telemetry_readings.cpp
  src/aiz/snapshot/snapshot.cpp
  src/aiz/snapshot/json_writer.cpp
)

if (AI_Z_PLATFORM_LINUX)
  set(AI_Z_PLATFORM_SOURCES
    src/aiz/platform/linux/dynlib_linux.cpp
    src/aiz/platform/linux/subprocess.cpp
    src/aiz/platform/linux/metrics/driver_probe.cpp
    src/aiz/platform/linux/config_paths_linux.cpp
    src/aiz/platform/linux/process_linux.cpp
    src/aiz/platform/linux/metrics/cpu_linux.cpp
    src/aiz/platform/linux/metrics/memory_linux.cpp
    src/aiz/platform/linux/metrics/disk_linux.cpp
    src/aiz/platform/linux/metrics/network_linux.cpp
    src/aiz/metrics/amd_rocm_smi.cpp
    src/aiz/hw/amd_specs_linux.cpp
    src/aiz/hw/intel_specs_linux.cpp
    src/aiz/metrics/amd_pcie.cpp
    src/aiz/metrics/amd_smi.cpp
    src/aiz/metrics/amd_process.cpp
    src/aiz/metrics/process_usage.cpp
    src/aiz/metrics/intel_drm.cpp
    src/aiz/metrics/linux_gpu_sysfs.cpp
    src/aiz/metrics/npu_linux.cpp
    src/aiz/hw/hardware_info.cpp
  )
elseif (AI_Z_PLATFORM_WINDOWS)
  set(AI_Z_PLATFORM_SOURCES
    src/aiz/platform/windows/dynlib_windows.cpp
    src/aiz/platform/windows/config_paths_windows.cpp
    src/aiz/platform/windows/desktop_gpu_sampler.cpp
    src/aiz/platform/windows/process_sampler.cpp
    src/aiz/platform/windows/process_windows.cpp
    src/aiz/platform/windows/metrics/cpu_windows.cpp
    src/aiz/platform/windows/metrics/memory_windows.cpp
    src/aiz/platform/windows/metrics/disk_windows.cpp
    src/aiz/platform/windows/metrics/network_windows.cpp
    src/aiz/metrics/windows_d3dkmt.cpp
    src/aiz/metrics/npu_windows.cpp
    src/aiz/metrics/linux_gpu_sysfs.cpp
    src/aiz/metrics/amd_rocm_smi_stub.cpp
    src/aiz/hw/hardware_info_windows.cpp
  )
endif()

# Build the core metrics library (shared with Python bindings)
add_library(aiz-core STATIC ${AI_Z_CORE_SOURCES} ${AI_Z_PLATFORM_SOURCES})
set_target_properties(aiz-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(aiz-core PUBLIC cxx_std_20)
target_include_directories(aiz-core PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<BUILD_INTERFACE:${AI_Z_GENERATED_DIR}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
# Read localized labels and symbols consistently in the core, CLI and tests.
target_compile_options(aiz-core PUBLIC "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/utf-8>")

# Platform compile definitions for core library
target_compile_definitions(aiz-core PUBLIC
  $<$<BOOL:${AI_Z_PLATFORM_LINUX}>:AI_Z_PLATFORM_LINUX>
  $<$<BOOL:${AI_Z_PLATFORM_WINDOWS}>:AI_Z_PLATFORM_WINDOWS>
)

target_compile_definitions(aiz-core PUBLIC
  $<$<BOOL:${AI_Z_ENABLE_NVML}>:AI_Z_ENABLE_NVML>
  $<$<BOOL:${AI_Z_ENABLE_CUDA}>:AI_Z_ENABLE_CUDA>
  $<$<BOOL:${AI_Z_ENABLE_HIP}>:AI_Z_ENABLE_HIP>
  $<$<BOOL:${AI_Z_ENABLE_LEVEL_ZERO}>:AI_Z_ENABLE_LEVEL_ZERO>
)

if (AI_Z_PLATFORM_LINUX)
  target_link_libraries(aiz-core PUBLIC dl)
  add_executable(ai-z-probe src/aiz/platform/linux/metrics/probe_main.cpp)
  target_link_libraries(ai-z-probe PRIVATE aiz-core)
  if (AI_Z_ENABLE_HIP)
    target_sources(aiz-core PRIVATE src/aiz/bench/gpu_hip.cpp)
    target_compile_definitions(aiz-core PRIVATE AI_Z_HAS_HIP)
    message(STATUS "ROCm benchmarks enabled (HIP and HIPRTC runtime loaded)")
  endif()
  option(AI_Z_ENABLE_AMD_SMI "Use AMD SMI headers when installed" ON)
  if (AI_Z_ENABLE_AMD_SMI)
    find_path(AI_Z_AMD_SMI_INCLUDE_DIR amd_smi/amdsmi.h HINTS ENV ROCM_PATH /opt/rocm PATH_SUFFIXES include)
    if (AI_Z_AMD_SMI_INCLUDE_DIR)
      # AMD SMI has changed its structs and lookup API between releases.
      # Probe the headers without linking a vendor library.
      include(CheckCXXSourceCompiles)
      include(CMakePushCheckState)
      cmake_push_check_state(RESET)
      set(CMAKE_REQUIRED_INCLUDES "${AI_Z_AMD_SMI_INCLUDE_DIR}")
      check_cxx_source_compiles([=[
        #include <amd_smi/amdsmi.h>
        int main() {
          amdsmi_gpu_metrics_t m{};
          amdsmi_asic_info_t info{};
          amdsmi_error_count_t errors{};
          amdsmi_bdf_t bdf{};
          amdsmi_processor_handle h{};
          static_assert(AMDSMI_LIB_VERSION_MAJOR > 0);
          (void)sizeof(amdsmi_get_processor_handle_from_bdf(bdf, &h));
          (void)sizeof(amdsmi_get_gpu_metrics_info(h, &m));
          (void)sizeof(amdsmi_get_gpu_asic_info(h, &info));
          (void)sizeof(amdsmi_get_gpu_total_ecc_count(h, &errors));
          (void)sizeof(amdsmi_get_gpu_memory_usage(h, AMDSMI_MEM_TYPE_GTT, nullptr));
          (void)sizeof(amdsmi_get_gpu_memory_total(h, AMDSMI_MEM_TYPE_VRAM, nullptr));
          (void)info.market_name;
          (void)bdf.as_uint;
          (void)m.current_socket_power;
          (void)m.voltage_gfx;
          (void)m.pcie_bandwidth_inst;
          (void)m.common_header.content_revision;
        }
      ]=] AI_Z_AMD_SMI_COMPATIBLE)
      # Static memory and cache queries are optional on older SMI releases.
      check_cxx_source_compiles([=[
        #include <amd_smi/amdsmi.h>
        int main() {
          amdsmi_vram_info_t v{};
          amdsmi_gpu_cache_info_t c{};
          (void)sizeof(amdsmi_get_gpu_vram_info(nullptr, &v));
          (void)sizeof(amdsmi_get_gpu_cache_info(nullptr, &c));
          (void)v.vram_bit_width;
          (void)c.cache[0].num_cache_instance;
          (void)AMDSMI_VRAM_TYPE_GDDR6;
        }
      ]=] AI_Z_AMD_SMI_SPECS)
      cmake_pop_check_state()
      if (AI_Z_AMD_SMI_COMPATIBLE)
        target_include_directories(aiz-core SYSTEM PRIVATE "${AI_Z_AMD_SMI_INCLUDE_DIR}")
        target_compile_definitions(aiz-core PRIVATE AI_Z_HAS_AMD_SMI)
        if (AI_Z_AMD_SMI_SPECS)
          target_compile_definitions(aiz-core PRIVATE AI_Z_HAS_AMD_SMI_SPECS)
        endif()
        message(STATUS "AMD SMI headers: ${AI_Z_AMD_SMI_INCLUDE_DIR} (runtime loaded)")
      endif()
    endif()
  endif()
elseif (AI_Z_PLATFORM_WINDOWS)
  target_link_libraries(aiz-core PUBLIC dxgi pdh setupapi iphlpapi psapi advapi32 shell32 ole32 oleaut32 wbemuuid)
endif()

if (AI_Z_BUILD_CLI OR AI_Z_BUILD_LINUX_GUI OR AI_Z_BUILD_WIN_GUI)
  # Shared by the CLI, desktop apps and native tests. Keep the terminal
  # lifecycle and FTXUI out of this library.
  add_library(aiz-cli-common STATIC
    src/aiz/dmon.cpp
    src/aiz/tui/tui_frame.cpp
    src/aiz/tui/tui_benchmarks.cpp
    src/aiz/tui/ncurses_bench.cpp
  )
  target_link_libraries(aiz-cli-common PUBLIC aiz-core)
endif()

if (AI_Z_BUILD_CLI)
  add_executable(ai-z
    src/main.cpp
    src/aiz/benchmark_cli.cpp
    src/aiz/tui/ncurses_bench_rows.cpp
  )
  target_link_libraries(ai-z PRIVATE aiz-cli-common)
  if (AI_Z_PLATFORM_LINUX)
    add_dependencies(ai-z ai-z-probe)
    target_sources(ai-z PRIVATE src/aiz/app.cpp src/aiz/platform/linux/clipboard_linux.cpp)
  elseif (AI_Z_PLATFORM_WINDOWS)
    target_sources(ai-z PRIVATE src/aiz/platform/windows/app_windows.cpp)
    set_target_properties(ai-z PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
  endif()

  # Windows: embed application icon and version info
  if (AI_Z_PLATFORM_WINDOWS)
    set(AI_Z_RC_FILE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/ai-z.rc")
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/ai-z.ico")
      target_sources(ai-z PRIVATE ${AI_Z_RC_FILE})
    endif()
  endif()
endif()

if (AI_Z_PLATFORM_WINDOWS)
  set(AI_Z_ADLX_INCLUDE_HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../ADLX/SDK/Include")
  if (AI_Z_ADLX_ROOT)
    list(APPEND AI_Z_ADLX_INCLUDE_HINTS "${AI_Z_ADLX_ROOT}/SDK/Include")
    list(APPEND AI_Z_ADLX_INCLUDE_HINTS "${AI_Z_ADLX_ROOT}/Include")
  endif()

  find_path(AI_Z_ADLX_INCLUDE_DIR
    NAMES ADLX.h ISystem1.h ISystem2.h
    HINTS ${AI_Z_ADLX_INCLUDE_HINTS}
  )

  if (AI_Z_ADLX_INCLUDE_DIR)
    target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${AI_Z_ADLX_INCLUDE_DIR}>")
    target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_ADLX_HEADERS=1)
    message(STATUS "ADLX headers found: ${AI_Z_ADLX_INCLUDE_DIR} (ADLX integration enabled)")
  else()
    target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_ADLX_HEADERS=0)
    message(STATUS "ADLX headers not found; AMD ADLX telemetry disabled. To enable, set -DAI_Z_ADLX_ROOT=... (expects SDK/Include) or provide ../ADLX/SDK/Include.")
  endif()

  # Intel IGCL (optional)
  set(AI_Z_IGCL_INCLUDE_HINTS "")
  list(APPEND AI_Z_IGCL_INCLUDE_HINTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/igcl")
  if (AI_Z_IGCL_ROOT)
    list(APPEND AI_Z_IGCL_INCLUDE_HINTS "${AI_Z_IGCL_ROOT}")
    list(APPEND AI_Z_IGCL_INCLUDE_HINTS "${AI_Z_IGCL_ROOT}/include")
  endif()

  find_path(AI_Z_IGCL_INCLUDE_DIR
    NAMES igcl_api.h
    HINTS ${AI_Z_IGCL_INCLUDE_HINTS}
  )

  set(AI_Z_IGCL_WRAPPER_HINTS "")
  list(APPEND AI_Z_IGCL_WRAPPER_HINTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/igcl")
  if (AI_Z_IGCL_ROOT)
    list(APPEND AI_Z_IGCL_WRAPPER_HINTS "${AI_Z_IGCL_ROOT}")
    list(APPEND AI_Z_IGCL_WRAPPER_HINTS "${AI_Z_IGCL_ROOT}/src")
    list(APPEND AI_Z_IGCL_WRAPPER_HINTS "${AI_Z_IGCL_ROOT}/Source")
    list(APPEND AI_Z_IGCL_WRAPPER_HINTS "${AI_Z_IGCL_ROOT}/source")
  endif()

  find_file(AI_Z_IGCL_WRAPPER_CPP
    NAMES cApiWrapper.cpp
    HINTS ${AI_Z_IGCL_WRAPPER_HINTS}
  )

  if (AI_Z_IGCL_INCLUDE_DIR AND AI_Z_IGCL_WRAPPER_CPP)
    target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${AI_Z_IGCL_INCLUDE_DIR}>")
    target_sources(aiz-core PRIVATE ${AI_Z_IGCL_WRAPPER_CPP})
    target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_IGCL_HEADERS=1)
    message(STATUS "IGCL headers+wrapper found (Intel telemetry enabled): ${AI_Z_IGCL_INCLUDE_DIR}")
  else()
    target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_IGCL_HEADERS=0)
    message(STATUS "IGCL headers+wrapper not found; Intel IGCL telemetry disabled. To enable, set -DAI_Z_IGCL_ROOT=... or place igcl_api.h + cApiWrapper.cpp under third_party/igcl/.")
  endif()
endif()

# The response parser has no network dependency and is shared with the dashboard.
if (AI_Z_BUILD_SDK OR AI_Z_BUILD_WIN_GUI OR AI_Z_BUILD_LINUX_GUI OR (AI_Z_BUILD_CLI AND (AI_Z_PLATFORM_LINUX OR BUILD_TESTING)))
  if (NOT TARGET nlohmann_json::nlohmann_json)
    find_package(nlohmann_json 3.10 CONFIG REQUIRED)
  endif()
  target_sources(aiz-core PRIVATE src/aiz/metrics/inference_parsers.cpp)
  target_link_libraries(aiz-core PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>")
endif()

if (AI_Z_BUILD_SDK)
  find_package(Threads REQUIRED)
  add_library(aiz-sdk STATIC
    src/aiz/sdk/sampling.cpp src/aiz/sdk/inference.cpp
    src/aiz/sdk/json.cpp src/aiz/sdk/benchmarks.cpp)
  add_library(aiz::sdk ALIAS aiz-sdk)
  if (TARGET ai-z-probe)
    add_executable(aiz::ai-z-probe ALIAS ai-z-probe)
    add_dependencies(aiz-sdk ai-z-probe)
  endif()
  set_target_properties(aiz-sdk PROPERTIES EXPORT_NAME sdk POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(aiz-sdk PUBLIC aiz-core Threads::Threads PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>")
endif()

if (AI_Z_BUILD_WIN_GUI OR AI_Z_BUILD_LINUX_GUI OR (AI_Z_BUILD_CLI AND (AI_Z_PLATFORM_LINUX OR BUILD_TESTING)))
  find_package(nlohmann_json 3.10 CONFIG REQUIRED)
  find_package(CURL 7.61 REQUIRED)
  add_library(aiz-inference STATIC
    src/aiz/metrics/inference.cpp
  )
  if (AI_Z_PLATFORM_LINUX)
    target_sources(aiz-inference PRIVATE src/aiz/platform/linux/inference_linux.cpp)
  endif()
  target_link_libraries(aiz-inference PRIVATE aiz-core nlohmann_json::nlohmann_json CURL::libcurl)
endif()

# Dashboard resources are also exercised by the native tests.
if (AI_Z_BUILD_WIN_GUI OR AI_Z_BUILD_LINUX_GUI OR (AI_Z_BUILD_CLI AND (AI_Z_PLATFORM_LINUX OR BUILD_TESTING)))
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aiz/tui/system-overview.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/views/dmon.json")
  file(READ "src/aiz/tui/system-overview.json" AI_Z_SYSTEM_OVERVIEW)
  file(READ "examples/views/dmon.json" AI_Z_DMON_VIEW)
  configure_file(src/aiz/tui/view_presets.inc.in "${AI_Z_GENERATED_DIR}/view_presets.inc" @ONLY)

  # Ship the assistant guide and schema inside the CLI, including portable builds.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/skills/ai-z/SKILL.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/views/view.schema.json")
  file(READ "skills/ai-z/SKILL.md" AI_Z_AGENT_GUIDE)
  file(READ "examples/views/view.schema.json" AI_Z_VIEW_SCHEMA)
  configure_file(src/aiz/agent_resources.inc.in "${AI_Z_GENERATED_DIR}/agent_resources.inc" @ONLY)

  add_library(aiz-custom-view STATIC src/aiz/tui/custom_view.cpp src/aiz/tui/custom_view_import.cpp)
  target_include_directories(aiz-custom-view PUBLIC include PRIVATE "${AI_Z_GENERATED_DIR}")
  target_link_libraries(aiz-custom-view PRIVATE nlohmann_json::nlohmann_json CURL::libcurl)

  add_library(aiz-dashboard STATIC
    src/aiz/agent.cpp
    src/aiz/tui/tui_core.cpp
    src/aiz/tui/tui_help.cpp
    src/aiz/tui/tui_llm.cpp
    src/aiz/tui/tui_memory_map.cpp
    src/aiz/tui/tui_monitoring.cpp
    src/aiz/tui/tui_history.cpp
    src/aiz/tui/tui_settings.cpp
    src/aiz/tui/tui_hardware.cpp
    src/aiz/tui/tui_processes.cpp
    src/aiz/tui/tui_custom_view.cpp
  )
  target_link_libraries(aiz-dashboard PUBLIC aiz-cli-common aiz-custom-view aiz-inference
                        PRIVATE nlohmann_json::nlohmann_json)
  if (AI_Z_PLATFORM_LINUX)
    target_sources(aiz-dashboard PRIVATE
      src/aiz/tui/ncurses_bootprobe.cpp
      src/aiz/tui/ncurses_sampler.cpp
      src/aiz/tui/dashboard_workers.cpp
      src/aiz/tui/dashboard_sampling.cpp
      src/aiz/tui/demo_sampler.cpp
    )
    if (AI_Z_BUILD_CLI)
      target_sources(ai-z PRIVATE src/aiz/tui/ftxui_ui.cpp)
      target_link_libraries(ai-z PRIVATE aiz-dashboard)
    endif()
  endif()
endif()

if (AI_Z_BUILD_LINUX_GUI OR AI_Z_BUILD_WIN_GUI)
  # Keep the dashboard model and saved connection handling identical on both
  # desktops. Neither UI toolkit is required to build or test this library.
  add_library(aiz-desktop STATIC gui/desktop/connections.cpp gui/desktop/pages.cpp gui/desktop/monitoring.cpp)
  target_include_directories(aiz-desktop PUBLIC gui/desktop src/aiz)
  target_link_libraries(aiz-desktop PUBLIC aiz-dashboard nlohmann_json::nlohmann_json)
endif()

if (AI_Z_BUILD_CLI)
  # FTXUI TUI library (cross-platform)
  set(AI_Z_BUNDLED_FTXUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ftxui")
  if (AI_Z_USE_BUNDLED_FTXUI AND EXISTS "${AI_Z_BUNDLED_FTXUI_DIR}/CMakeLists.txt")
    # Keep FTXUI lean when bundled.
    set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "Build FTXUI examples" FORCE)
    set(FTXUI_BUILD_DOCS OFF CACHE BOOL "Build FTXUI docs" FORCE)
    set(FTXUI_BUILD_TESTS OFF CACHE BOOL "Build FTXUI tests" FORCE)
    set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "Enable FTXUI install" FORCE)
    add_subdirectory(third_party/ftxui EXCLUDE_FROM_ALL)
  else()
    find_package(ftxui CONFIG REQUIRED)
  endif()
  target_link_libraries(ai-z PRIVATE ftxui::screen)
  if (AI_Z_PLATFORM_LINUX)
    target_link_libraries(ai-z PRIVATE ftxui::dom ftxui::component)
  endif()
endif()

# Enable real ONNX Runtime benchmarks when headers are available.
# Note: ONNX Runtime C API headers use MSVC-specific calling conventions that
# don't work with MinGW/GCC, so we skip them on MSYS2/MinGW builds.
option(AI_Z_ENABLE_ONNXRUNTIME "Enable ONNX Runtime C API header detection" ON)

set(AI_Z_ONNXRUNTIME_INCLUDE_HINTS "")
if (AI_Z_ENABLE_ONNXRUNTIME AND NOT MINGW)
  list(APPEND AI_Z_ONNXRUNTIME_INCLUDE_HINTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime")
endif()
if (AI_Z_ONNXRUNTIME_ROOT)
  list(APPEND AI_Z_ONNXRUNTIME_INCLUDE_HINTS "${AI_Z_ONNXRUNTIME_ROOT}/include")
endif()

if (AI_Z_ENABLE_ONNXRUNTIME AND NOT MINGW)
  find_path(AI_Z_ONNXRUNTIME_INCLUDE_DIR
    NAMES onnxruntime_c_api.h
    HINTS ${AI_Z_ONNXRUNTIME_INCLUDE_HINTS}
    PATHS /usr/local/include /usr/include
  )
else()
  set(AI_Z_ONNXRUNTIME_INCLUDE_DIR "")
endif()

if (AI_Z_ONNXRUNTIME_INCLUDE_DIR)
  target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${AI_Z_ONNXRUNTIME_INCLUDE_DIR}>")
  target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_ONNXRUNTIME_C_API=1)
  message(STATUS "ONNX Runtime C API headers found: ${AI_Z_ONNXRUNTIME_INCLUDE_DIR} (real ORT benchmarks enabled)")
elseif (MINGW)
  message(STATUS "ONNX Runtime C API headers skipped on MinGW (MSVC-specific calling conventions not supported)")
else()
  message(STATUS "ONNX Runtime C API support unavailable or disabled. CPU MatMul will be unavailable.")
endif()

# On 64-bit targets the benchmark and Sysman loaders use the bundled ABI declarations.
if (AI_Z_ENABLE_LEVEL_ZERO AND CMAKE_SIZEOF_VOID_P EQUAL 8)
  target_sources(aiz-core PRIVATE src/aiz/bench/gpu_level_zero.cpp src/aiz/metrics/intel_eu.cpp)
  target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_LEVEL_ZERO_BENCH AI_Z_HAS_LEVEL_ZERO_SYSMAN=1)
elseif (AI_Z_PLATFORM_LINUX AND AI_Z_ENABLE_LEVEL_ZERO)
  find_path(AI_Z_LEVEL_ZERO_INCLUDE_DIR NAMES level_zero/zes_api.h)
  if (AI_Z_LEVEL_ZERO_INCLUDE_DIR)
    target_sources(aiz-core PRIVATE src/aiz/metrics/intel_eu.cpp)
    target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${AI_Z_LEVEL_ZERO_INCLUDE_DIR}>")
    target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_LEVEL_ZERO_SYSMAN=1)
  endif()
endif()

if (AI_Z_ENABLE_CUDA)
  # CUDA is runtime-loaded via libcuda (driver API). No compile-time CUDA toolkit required.
  target_sources(aiz-core PRIVATE
    src/aiz/bench/pcie_bandwidth_cuda.cpp
    src/aiz/bench/gpu_compute_cuda.cpp
  )
endif()

if (AI_Z_ENABLE_OPENCL)
  # Runtime-loaded; only need headers at build time.
  set(AI_Z_VCPKG_INCLUDE_HINTS "")
  if (DEFINED VCPKG_TARGET_TRIPLET)
    list(APPEND AI_Z_VCPKG_INCLUDE_HINTS
      "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/include"
      "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows/include"
    )
  endif()
  if (DEFINED ENV{VCPKG_INSTALLED_DIR} AND DEFINED VCPKG_TARGET_TRIPLET)
    list(APPEND AI_Z_VCPKG_INCLUDE_HINTS
      "$ENV{VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include"
      "$ENV{VCPKG_INSTALLED_DIR}/x64-windows/include"
    )
  endif()

  find_path(AI_Z_OPENCL_INCLUDE_DIR
    NAMES CL/cl.h OpenCL/opencl.h
    HINTS ${AI_Z_VCPKG_INCLUDE_HINTS} ENV ROCM_PATH
    PATHS /opt/rocm
    PATH_SUFFIXES include
  )

  if (NOT AI_Z_OPENCL_INCLUDE_DIR)
    if (AI_Z_PLATFORM_WINDOWS)
      message(FATAL_ERROR "AI_Z_ENABLE_OPENCL=ON but OpenCL headers were not found. On Windows we expect these via vcpkg (dependency: opencl).")
    else()
      message(WARNING "AI_Z_ENABLE_OPENCL=ON but OpenCL headers were not found; disabling OpenCL backend. Configure with -DAI_Z_ENABLE_OPENCL=OFF to silence.")
      set(AI_Z_ENABLE_OPENCL OFF CACHE BOOL "Enable OpenCL benchmarks/backends" FORCE)
    endif()
  else()
    # Retain the queue creation entry point for OpenCL 1.2 drivers.
    target_compile_definitions(aiz-core PUBLIC AI_Z_ENABLE_OPENCL CL_USE_DEPRECATED_OPENCL_1_2_APIS)
    target_sources(aiz-core PRIVATE
      src/aiz/dyn/opencl.cpp
      src/aiz/bench/pcie_bandwidth_opencl.cpp
      src/aiz/bench/gpu_compute_opencl.cpp
      src/aiz/bench/opencl_inference.cpp
    )
    target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${AI_Z_OPENCL_INCLUDE_DIR}>")
  endif()
endif()

if (AI_Z_ENABLE_VULKAN)
  # Runtime-loaded; only need headers at build time (no Vulkan SDK required).
  set(AI_Z_VCPKG_INCLUDE_HINTS "")
  if (DEFINED VCPKG_TARGET_TRIPLET)
    list(APPEND AI_Z_VCPKG_INCLUDE_HINTS
      "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/include"
      "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows/include"
    )
  endif()
  if (DEFINED ENV{VCPKG_INSTALLED_DIR} AND DEFINED VCPKG_TARGET_TRIPLET)
    list(APPEND AI_Z_VCPKG_INCLUDE_HINTS
      "$ENV{VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include"
      "$ENV{VCPKG_INSTALLED_DIR}/x64-windows/include"
    )
  endif()

  find_path(AI_Z_VULKAN_INCLUDE_DIR
    NAMES vulkan/vulkan.h
    HINTS ${AI_Z_VCPKG_INCLUDE_HINTS}
    PATH_SUFFIXES include
  )

  if (NOT AI_Z_VULKAN_INCLUDE_DIR)
    if (AI_Z_PLATFORM_WINDOWS)
      message(FATAL_ERROR "AI_Z_ENABLE_VULKAN=ON but Vulkan headers were not found. On Windows we expect these via vcpkg (dependency: vulkan).")
    else()
      message(WARNING "AI_Z_ENABLE_VULKAN=ON but Vulkan headers were not found; disabling Vulkan backend. Configure with -DAI_Z_ENABLE_VULKAN=OFF to silence.")
      set(AI_Z_ENABLE_VULKAN OFF CACHE BOOL "Enable Vulkan benchmarks/backends" FORCE)
    endif()
  else()
    target_compile_definitions(aiz-core PUBLIC AI_Z_ENABLE_VULKAN)
    target_sources(aiz-core PRIVATE
      src/aiz/dyn/vulkan.cpp
      src/aiz/bench/pcie_bandwidth_vulkan.cpp
      src/aiz/bench/gpu_compute_vulkan.cpp
    )

    target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${AI_Z_VULKAN_INCLUDE_DIR}>")

    # Optional: shaderc enables runtime GLSL->SPIR-V compilation for Vulkan compute benchmarks.
    # Install via distro package (e.g. libshaderc-dev) to enable.
    find_package(shaderc CONFIG QUIET)
    set(AI_Z_SHADERC_FOUND FALSE)
    if (shaderc_FOUND)
      set(AI_Z_SHADERC_FOUND TRUE)
      set(AI_Z_SDK_FIND_SHADERC_CONFIG ON)
      if (TARGET shaderc::shaderc)
        target_link_libraries(aiz-core PUBLIC shaderc::shaderc)
      elseif (TARGET shaderc_shared)
        target_link_libraries(aiz-core PUBLIC shaderc_shared)
      elseif (TARGET shaderc)
        target_link_libraries(aiz-core PUBLIC shaderc)
      endif()
    else()
      # Many distros ship shaderc without a CMake config package; try pkg-config and plain find.
      find_package(PkgConfig QUIET)
      if (PkgConfig_FOUND)
        pkg_check_modules(SHADERC QUIET shaderc)
      endif()

      find_path(SHADERC_INCLUDE_DIR shaderc/shaderc.hpp
        HINTS ${SHADERC_INCLUDE_DIRS}
      )
      find_library(SHADERC_LIBRARY
        NAMES shaderc_shared shaderc_combined shaderc
        HINTS ${SHADERC_LIBRARY_DIRS}
      )
      if (SHADERC_INCLUDE_DIR AND SHADERC_LIBRARY)
        set(AI_Z_SHADERC_FOUND TRUE)
        target_include_directories(aiz-core PUBLIC "$<BUILD_INTERFACE:${SHADERC_INCLUDE_DIR}>")
        target_link_libraries(aiz-core PUBLIC "$<BUILD_INTERFACE:${SHADERC_LIBRARY}>"
                              "$<INSTALL_INTERFACE:aiz_shaderc_library>")
        set(AI_Z_SDK_FIND_SHADERC_LIBRARY ON)
      endif()
    endif()

    if (AI_Z_SHADERC_FOUND)
      target_compile_definitions(aiz-core PUBLIC AI_Z_HAS_SHADERC)
    else()
      message(STATUS "shaderc not found; runtime GLSL->SPIR-V compilation disabled (Vulkan FP32 uses embedded SPIR-V).")
    endif()
  endif()
endif()

# Apply opt-in warnings only to AI-Z targets, including the shared objects.
function(aiz_warnings target)
  if (AI_Z_ENABLE_WARNINGS)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    elseif (MSVC)
      target_compile_options(${target} PRIVATE /W4)
    endif()
  endif()
endfunction()
foreach(target IN ITEMS aiz-core aiz-sdk ai-z-probe aiz-custom-view aiz-inference aiz-cli-common aiz-dashboard aiz-desktop ai-z)
  if (TARGET ${target})
    aiz_warnings(${target})
  endif()
endforeach()

if (BUILD_TESTING)
  add_subdirectory(tests)
endif()

if (AI_Z_BUILD_LINUX_GUI)
  add_subdirectory(gui/linux)
endif()

if(AI_Z_BUILD_WIN_GUI)
  add_subdirectory(gui/win)
  if (TARGET ai-z)
    add_dependencies(ai-z ai-z-gui)
  endif()
endif()

if (AI_Z_BUILD_SDK)
  include(CMakePackageConfigHelpers)
  set(sdk_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/aiz")
  configure_package_config_file(cmake/aizConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/aizConfig.cmake"
    INSTALL_DESTINATION "${sdk_config_dir}")
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/aizConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
  # CLI packages keep their established runtime-only layout. SDK consumers may
  # explicitly install the SDK component from any configuration.
  set(sdk_component COMPONENT SDK)
  if (AI_Z_BUILD_CLI OR AI_Z_BUILD_WIN_GUI OR AI_Z_BUILD_LINUX_GUI)
    list(APPEND sdk_component EXCLUDE_FROM_ALL)
  endif()
  install(TARGETS aiz-core aiz-sdk EXPORT aizTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" ${sdk_component})
  if (AI_Z_PLATFORM_LINUX)
    install(TARGETS ai-z-probe EXPORT aizTargets RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" ${sdk_component})
  endif()
  install(EXPORT aizTargets NAMESPACE aiz:: DESTINATION "${sdk_config_dir}" ${sdk_component})
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/aizConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/aizConfigVersion.cmake"
    DESTINATION "${sdk_config_dir}" ${sdk_component})
  install(DIRECTORY include/aiz DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" ${sdk_component}
    FILES_MATCHING PATTERN "*.h" PATTERN "tui" EXCLUDE PATTERN "app.h" EXCLUDE PATTERN "dyn" EXCLUDE)
  install(FILES "${AI_Z_GENERATED_DIR}/aiz/version.h" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/aiz" ${sdk_component})
  install(FILES LICENSE python/aiz/LICENSE-nlohmann-json DESTINATION "${CMAKE_INSTALL_DOCDIR}" ${sdk_component})
  if (AI_Z_ONNXRUNTIME_INCLUDE_DIR)
    install(FILES third_party/onnxruntime/LICENSE.onnxruntime DESTINATION "${CMAKE_INSTALL_DOCDIR}" ${sdk_component})
  endif()
  if (AI_Z_ENABLE_LEVEL_ZERO AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    install(FILES third_party/level_zero/LICENSE DESTINATION "${CMAKE_INSTALL_DOCDIR}"
      RENAME LICENSE-level-zero ${sdk_component})
  endif()
endif()

# Runtime files shared by the Linux apps.
if (AI_Z_BUILD_CLI OR AI_Z_BUILD_LINUX_GUI)
  set(AI_Z_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
  if (AI_Z_INSTALL_BINDIR STREQUAL "")
    set(AI_Z_INSTALL_BINDIR "bin")
  endif()

  if (AI_Z_PLATFORM_LINUX)
    install(TARGETS ai-z-probe RUNTIME DESTINATION "${AI_Z_INSTALL_BINDIR}")
    install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DOCDIR}")
  endif()
  if (AI_Z_ENABLE_LEVEL_ZERO AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(AI_Z_NOTICE_DIR "${CMAKE_INSTALL_DOCDIR}")
    if (AI_Z_PLATFORM_WINDOWS)
      set(AI_Z_NOTICE_DIR "${AI_Z_INSTALL_BINDIR}")
    endif()
    install(FILES third_party/level_zero/LICENSE DESTINATION "${AI_Z_NOTICE_DIR}" RENAME LICENSE-level-zero)
  endif()
endif()

if (AI_Z_BUILD_CLI)
  install(TARGETS ai-z RUNTIME DESTINATION "${AI_Z_INSTALL_BINDIR}")

  # Windows: best-effort staging of Intel Level Zero loader next to ai-z.exe.
  # IGCL loads ze_loader.dll dynamically (not a link-time dependency), but having it
  # app-local improves portability and enables Intel PCIe telemetry on systems that
  # don't already have the loader on PATH.
  if (AI_Z_PLATFORM_WINDOWS)
    set(AI_Z_ZE_LOADER_HINTS
      "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows/bin"
      "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/bin"
    )
    if (DEFINED ENV{VCPKG_INSTALLED_DIR})
      list(APPEND AI_Z_ZE_LOADER_HINTS "$ENV{VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
      list(APPEND AI_Z_ZE_LOADER_HINTS "$ENV{VCPKG_INSTALLED_DIR}/x64-windows/bin")
    endif()

    find_file(AI_Z_ZE_LOADER_DLL
      NAMES ze_loader.dll
      HINTS ${AI_Z_ZE_LOADER_HINTS}
    )

    if (AI_Z_ZE_LOADER_DLL)
      add_custom_command(TARGET ai-z POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${AI_Z_ZE_LOADER_DLL}"
          "$<TARGET_FILE_DIR:ai-z>/ze_loader.dll"
        VERBATIM
      )
      install(FILES "${AI_Z_ZE_LOADER_DLL}"
        DESTINATION "${AI_Z_INSTALL_BINDIR}"
        OPTIONAL
      )
    endif()
  endif()

  # Windows: bundle MSVC runtime DLLs app-locally when installing.
  # This makes portable zips/installers runnable on clean machines without requiring
  # the Visual C++ Redistributable to be preinstalled.
  if (MSVC)
    include(InstallRequiredSystemLibraries)
    if (CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
      install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}
        DESTINATION "${AI_Z_INSTALL_BINDIR}"
      )
    endif()
  endif()

  install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/docs/ai-z.1
    DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
  )

  # Linux: install desktop entry and icons
  if (AI_Z_PLATFORM_LINUX)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/ai-z.desktop
      DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
    )
    
    # Install icons to hicolor theme
    set(AI_Z_ICON_SIZES 16 32 48 256)
    foreach(size ${AI_Z_ICON_SIZES})
      install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/icons/hicolor/${size}x${size}/apps/ai-z.png
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${size}x${size}/apps
      )
    endforeach()
  endif()

  # Packaging
  set(CPACK_PACKAGE_NAME "ai-z")
  set(CPACK_PACKAGE_VENDOR "ai-z")
  set(CPACK_PACKAGE_CONTACT "ai-z")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "C++ TUI app for performance timelines (CPU/GPU/Disk/PCIe) and benchmarks")
  set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})

  if (AI_Z_PLATFORM_LINUX)
    set(CPACK_GENERATOR "DEB")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "ai-z")
    set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
    set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")

    # Let dpkg-shlibdeps compute shared-library dependencies when available.
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  endif()

  include(CPack)
endif()  # AI_Z_BUILD_CLI
