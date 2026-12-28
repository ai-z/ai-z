# Python bindings for AI-Z metrics (Linux only)
#
# This CMakeLists.txt is used by scikit-build-core for pip installs.
# It builds the extension against aiz-core from the checkout or source archive.

cmake_minimum_required(VERSION 3.16)

project(aiz-python LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Disable CLI build - we only need the aiz-core library for Python bindings
# This skips FTXUI dependency which isn't available in manylinux containers
set(AI_Z_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

if (SKBUILD_PROJECT_VERSION)
  set(AI_Z_VERSION_OVERRIDE "${SKBUILD_PROJECT_VERSION}" CACHE STRING "" FORCE)
endif()
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/core/CMakeLists.txt")
  set(AI_Z_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/core")
else()
  set(AI_Z_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif()
add_subdirectory("${AI_Z_CORE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/ai-z-build" EXCLUDE_FROM_ALL)

# Find Python and pybind11
find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
find_package(pybind11 CONFIG REQUIRED)

# Build the Python extension module - links against aiz-core from parent
pybind11_add_module(_aiz_core
  ${CMAKE_CURRENT_SOURCE_DIR}/src/bindings.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/benchmarks.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/samplers.cpp
  ${AI_Z_CORE_DIR}/src/aiz/metrics/inference_parsers.cpp
)

# The streaming readers are internal to the native core.
target_include_directories(_aiz_core PRIVATE "${AI_Z_CORE_DIR}/src")
target_link_libraries(_aiz_core PRIVATE aiz-core)

# Parse caller-supplied responses without linking the CLI HTTP client.
find_package(nlohmann_json 3.10 CONFIG QUIET)
if (nlohmann_json_FOUND)
  target_link_libraries(_aiz_core PRIVATE nlohmann_json::nlohmann_json)
else()
  execute_process(
    COMMAND "${Python3_EXECUTABLE}" -c "import nlohmann_json; print(nlohmann_json.get_include())"
    OUTPUT_VARIABLE JSON_INCLUDE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if (NOT EXISTS "${JSON_INCLUDE_DIR}/nlohmann/json.hpp")
    message(FATAL_ERROR "Install nlohmann-json in the Python build environment")
  endif()
  target_include_directories(_aiz_core SYSTEM PRIVATE "${JSON_INCLUDE_DIR}")
endif()

# Install the module
add_dependencies(_aiz_core ai-z-probe)
install(TARGETS _aiz_core ai-z-probe DESTINATION aiz)
install(FILES "${AI_Z_CORE_DIR}/LICENSE" DESTINATION aiz)
install(FILES "${AI_Z_CORE_DIR}/third_party/level_zero/LICENSE" DESTINATION aiz RENAME LICENSE-level-zero)
