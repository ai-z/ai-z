# Unit tests (Catch2)

# Network-free by default: prefer system Catch2 (v2 or v3).
# Optional fallbacks:
# -DAI_Z_CATCH2_SOURCE_DIR=/path/to/Catch2 (local checkout)
# -DAI_Z_FETCH_CATCH2=ON (FetchContent from GitHub)
option(AI_Z_FETCH_CATCH2 "Fetch Catch2 via FetchContent" OFF)
set(AI_Z_CATCH2_SOURCE_DIR "" CACHE PATH "Path to a local Catch2 source checkout")
option(AI_Z_REQUIRE_CATCH2 "Fail configure if Catch2 is missing (otherwise skip building tests)" ON)

# Test backend selection:
# - auto: use Catch2 if available, else fall back to a tiny built-in runner
# - catch2: require Catch2
# - minitest: always use the built-in runner
set(AI_Z_TEST_BACKEND "auto" CACHE STRING "Test backend: auto|catch2|minitest")
set_property(CACHE AI_Z_TEST_BACKEND PROPERTY STRINGS auto catch2 minitest)

set(_ai_z_use_catch2 OFF)

if (AI_Z_TEST_BACKEND STREQUAL "catch2" OR AI_Z_TEST_BACKEND STREQUAL "auto")
  if (AI_Z_CATCH2_SOURCE_DIR)
    if (EXISTS "${AI_Z_CATCH2_SOURCE_DIR}/CMakeLists.txt")
      add_subdirectory("${AI_Z_CATCH2_SOURCE_DIR}" catch2-build)
    else()
      message(FATAL_ERROR "AI_Z_CATCH2_SOURCE_DIR is set but does not look like a Catch2 checkout: ${AI_Z_CATCH2_SOURCE_DIR}")
    endif()
  else()
    find_package(Catch2 3 CONFIG QUIET)
    if (NOT Catch2_FOUND)
      find_package(Catch2 2 CONFIG QUIET)
    endif()

    if (NOT Catch2_FOUND AND AI_Z_FETCH_CATCH2)
      include(FetchContent)
      FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.5.4
      )
      FetchContent_MakeAvailable(Catch2)
    endif()
  endif()

  if (TARGET Catch2::Catch2 OR TARGET Catch2::Catch2WithMain)
    set(_ai_z_use_catch2 ON)
  endif()
endif()

if (AI_Z_TEST_BACKEND STREQUAL "catch2" AND NOT _ai_z_use_catch2)
  message(FATAL_ERROR
    "Catch2 was requested (AI_Z_TEST_BACKEND=catch2) but was not found. Options:\n"
    "- Install Catch2 (e.g. Ubuntu/Debian: sudo apt-get install catch2).\n"
    "- Or set -DAI_Z_CATCH2_SOURCE_DIR=/path/to/Catch2 (local checkout).\n"
    "- Or configure with -DAI_Z_FETCH_CATCH2=ON (requires network access).\n"
    "- Or set -DAI_Z_TEST_BACKEND=minitest to use the built-in test runner."
  )
endif()

if (AI_Z_TEST_BACKEND STREQUAL "auto" AND NOT _ai_z_use_catch2 AND AI_Z_REQUIRE_CATCH2)
  message(WARNING "Catch2 not found; falling back to built-in minitest runner. Set -DAI_Z_TEST_BACKEND=catch2 to require Catch2.")
endif()

add_executable(ai-z-tests
  test_config.cpp
  test_core_api.cpp
  test_bandwidth.cpp
  test_windows_adapter.cpp
  test_framework.h
  minitest.h
  test_timeline.cpp
  test_version.cpp
  test_snapshot.cpp
  test_gpu_compute.cpp
  test_nvidia_specs.cpp
  test_nvidia_counters.cpp
  test_intel_eu.cpp
)
target_link_libraries(ai-z-tests PRIVATE aiz-core)

if (AI_Z_PLATFORM_WINDOWS)
  target_sources(ai-z-tests PRIVATE test_windows_process_inventory.cpp)
endif()

if (AI_Z_PLATFORM_LINUX)
  target_sources(ai-z-tests PRIVATE
    test_subprocess.cpp
    test_cpu_usage.cpp
    test_npu_linux.cpp
    test_intel_pcie.cpp
    test_intel_telemetry.cpp
    test_amd_pcie.cpp
    test_amd_telemetry.cpp
  )
endif()
if (AI_Z_BUILD_CLI AND AI_Z_PLATFORM_LINUX)
  target_sources(ai-z-tests PRIVATE test_tui_sampling.cpp)
endif()
if (AI_Z_BUILD_CLI)
  target_link_libraries(ai-z-tests PRIVATE aiz-dashboard nlohmann_json::nlohmann_json)
  target_sources(ai-z-tests PRIVATE
    test_dmon.cpp
    test_cpu_bars.cpp
    test_monitoring.cpp
    test_overview.cpp
    test_llm_view.cpp
    test_memory_map.cpp
    test_timeline_view.cpp
    test_tui_history.cpp
    test_benchmarks.cpp
    test_hardware.cpp
    test_processes.cpp
    test_custom_view.cpp
    test_inference.cpp
  )
endif()

target_compile_features(ai-z-tests PRIVATE cxx_std_20)

target_include_directories(ai-z-tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}
  ${CMAKE_CURRENT_LIST_DIR}/../include
  ${AI_Z_GENERATED_DIR}
)

function(aiz_test_backend target)
  if (_ai_z_use_catch2)
    target_compile_definitions(${target} PRIVATE AI_Z_TEST_BACKEND_CATCH2=1)
    if (TARGET Catch2::Catch2WithMain)
      target_link_libraries(${target} PRIVATE Catch2::Catch2WithMain)
      return()
    endif()
    target_link_libraries(${target} PRIVATE Catch2::Catch2)
  endif()
  target_sources(${target} PRIVATE test_main.cpp)
endfunction()

aiz_test_backend(ai-z-tests)
if (AI_Z_BUILD_LINUX_GUI)
  add_executable(ai-z-test-linux-connections
    test_linux_connections.cpp ../gui/linux/native/connections.cpp)
  target_include_directories(ai-z-test-linux-connections PRIVATE ../src/aiz ../gui/linux/native)
  target_link_libraries(ai-z-test-linux-connections PRIVATE aiz-dashboard nlohmann_json::nlohmann_json)
  aiz_test_backend(ai-z-test-linux-connections)
  add_test(NAME ai-z-linux-connections COMMAND ai-z-test-linux-connections)
endif()
if (_ai_z_use_catch2)
  include(Catch OPTIONAL)
endif()
if (_ai_z_use_catch2 AND COMMAND catch_discover_tests)
  catch_discover_tests(ai-z-tests)
else()
  add_test(NAME ai-z-tests COMMAND ai-z-tests)
endif()

if (AI_Z_PLATFORM_LINUX)
  # Load a different driver per process. Keep its search path out of regular
  # tests so AI_Z_TEST_NVML can still exercise the host GPU.
  add_executable(ai-z-test-nvml test_nvml_driver.cpp)
  add_library(rocm-fixture SHARED fixtures/rocm.cpp)
  set_target_properties(rocm-fixture PROPERTIES OUTPUT_NAME rocm_smi64 SOVERSION 1
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/rocm-fixture")
  add_dependencies(ai-z-test-nvml ai-z-probe rocm-fixture)
  add_dependencies(ai-z-tests ai-z-probe)
  # Test binaries live one directory below the build-tree helper.
  add_custom_command(TARGET ai-z-tests POST_BUILD COMMAND "${CMAKE_COMMAND}" -E create_symlink
      "$<TARGET_FILE:ai-z-probe>" "$<TARGET_FILE_DIR:ai-z-tests>/ai-z-probe" VERBATIM)
  target_link_libraries(ai-z-test-nvml PRIVATE aiz-core)
  target_compile_features(ai-z-test-nvml PRIVATE cxx_std_20)
  aiz_test_backend(ai-z-test-nvml)
  function(aiz_nvml_fixture omit abi)
    set(driver nvml-fixture-${omit})
    add_library(${driver} SHARED fixtures/nvml.cpp)
    target_compile_features(${driver} PRIVATE cxx_std_20)
    target_compile_definitions(${driver} PRIVATE OMIT_${omit} PROCESS_ABI=${abi})
    set_target_properties(${driver} PROPERTIES OUTPUT_NAME nvidia-ml SOVERSION 1
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${driver}")
    add_dependencies(ai-z-test-nvml ${driver})
    add_test(NAME ai-z-nvml-${omit} COMMAND ai-z-test-nvml)
    set(path "$<TARGET_FILE_DIR:${driver}>:$<TARGET_FILE_DIR:rocm-fixture>")
    if (NOT "$ENV{LD_LIBRARY_PATH}" STREQUAL "")
      string(APPEND path ":$ENV{LD_LIBRARY_PATH}")
    endif()
    set_tests_properties(ai-z-nvml-${omit} PROPERTIES
      ENVIRONMENT "LD_LIBRARY_PATH=${path};AI_Z_FIXTURE_OMIT=${omit};AI_Z_PROBE_PATH=$<TARGET_FILE:ai-z-probe>")
  endfunction()
  aiz_nvml_fixture(none 3)
  if (AI_Z_ENABLE_NVML)
    aiz_nvml_fixture(power 1)
    aiz_nvml_fixture(memory 2)
    aiz_nvml_fixture(util 3)
    aiz_nvml_fixture(temp 3)
  endif()
endif()

if (TARGET ai-z)
  add_test(NAME ai-z-cli-routing COMMAND "${CMAKE_COMMAND}"
    "-DCLI=$<TARGET_FILE:ai-z>" -P "${CMAKE_CURRENT_LIST_DIR}/cli_routing.cmake")
endif()

aiz_warnings(ai-z-tests)

if (AI_Z_PLATFORM_LINUX AND TARGET ai-z)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if (Python3_Interpreter_FOUND)
    add_test(NAME ai-z-snapshot-cli COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_LIST_DIR}/snapshot_cli.py" "$<TARGET_FILE:ai-z>"
      "$<TARGET_FILE_DIR:nvml-fixture-none>" "${AI_Z_ENABLE_NVML}")
    set_tests_properties(ai-z-snapshot-cli PROPERTIES TIMEOUT 45)
    add_test(NAME ai-z-tui-cli COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_LIST_DIR}/tui_cli.py" "$<TARGET_FILE:ai-z>"
      "${PROJECT_SOURCE_DIR}/examples/views/dmon.json")
    set_tests_properties(ai-z-tui-cli PROPERTIES TIMEOUT 20)
  endif()
endif()

if (AI_Z_PLATFORM_LINUX AND AI_Z_ONNXRUNTIME_INCLUDE_DIR)
  add_library(ort-fixture SHARED fixtures/ort.cpp)
  target_include_directories(ort-fixture PRIVATE "${AI_Z_ONNXRUNTIME_INCLUDE_DIR}")
  add_executable(ai-z-test-ort test_ort.cpp)
  target_link_libraries(ai-z-test-ort PRIVATE aiz-core)
  add_dependencies(ai-z-test-ort ort-fixture rocm-fixture)
  aiz_test_backend(ai-z-test-ort)
  foreach(library IN ITEMS ort-fixture rocm-fixture)
    add_test(NAME ai-z-ort-${library} COMMAND ai-z-test-ort)
    set_tests_properties(ai-z-ort-${library} PROPERTIES ENVIRONMENT
      "AI_Z_TEST_ORT=$<TARGET_FILE:ort-fixture>;AI_Z_ONNXRUNTIME_PATH=$<TARGET_FILE:${library}>")
  endforeach()
  if (TARGET ai-z)
    add_test(NAME ai-z-benchmark-cli-status COMMAND "${CMAKE_COMMAND}"
      "-DCLI=$<TARGET_FILE:ai-z>" "-DORT=$<TARGET_FILE:ort-fixture>" "-DNO_ORT=$<TARGET_FILE:rocm-fixture>"
      -P "${CMAKE_CURRENT_LIST_DIR}/benchmark_status.cmake")
  endif()
endif()

if (TARGET aiz-sdk)
  target_link_libraries(ai-z-tests PRIVATE aiz-sdk nlohmann_json::nlohmann_json)
  target_sources(ai-z-tests PRIVATE test_sdk.cpp)
  add_test(NAME ai-z-sdk-install COMMAND "${CMAKE_COMMAND}"
    "-DBUILD_DIR=${PROJECT_BINARY_DIR}" "-DCONFIG=$<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,Release>"
    "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}" "-DTOOLSET=${CMAKE_GENERATOR_TOOLSET}"
    "-DCOMPILER=${CMAKE_CXX_COMPILER}" "-DTOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}" "-DVCPKG_DIR=${VCPKG_INSTALLED_DIR}"
    "-DTRIPLET=${VCPKG_TARGET_TRIPLET}" -P "${CMAKE_CURRENT_LIST_DIR}/sdk_install.cmake")
endif()
