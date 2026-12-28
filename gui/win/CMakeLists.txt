find_package(nlohmann_json 3.10 CONFIG REQUIRED)
find_program(AI_Z_DOTNET NAMES dotnet REQUIRED)
add_library(ai-z-gui-core SHARED ../../src/aiz/winbridge/bridge.cpp ../../src/aiz/winbridge/benchmark.cpp
  ../../src/aiz/dmon.cpp)
target_link_libraries(ai-z-gui-core PRIVATE aiz-core aiz-inference nlohmann_json::nlohmann_json)
set(gui_output "${CMAKE_BINARY_DIR}/$<CONFIG>/gui")
set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
include(InstallRequiredSystemLibraries)
add_custom_target(ai-z-gui ALL
  COMMAND "${AI_Z_DOTNET}" publish Aiz.Gui.csproj -c "$<CONFIG>" -p:Platform=x64 -o "${gui_output}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:ai-z-gui-core>" ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} "${gui_output}"
  COMMAND "${CMAKE_COMMAND}" "-Dbridge_dir=$<TARGET_FILE_DIR:ai-z-gui-core>" "-Dpublish_dir=${gui_output}"
    "-Dtriplet_dir=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}" -P "${CMAKE_CURRENT_SOURCE_DIR}/stage.cmake"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  DEPENDS ai-z-gui-core
  VERBATIM)

install(DIRECTORY "${gui_output}/" DESTINATION "${CMAKE_INSTALL_BINDIR}/gui")

if(BUILD_TESTING)
  add_test(NAME ai-z-gui-smoke COMMAND "${gui_output}/Aiz.Gui.exe" --smoke)
  set_tests_properties(ai-z-gui-smoke PROPERTIES TIMEOUT 60)
endif()
