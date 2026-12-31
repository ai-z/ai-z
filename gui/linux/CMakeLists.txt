find_package(PkgConfig REQUIRED)
# Cargo invokes pkg-config at build time. Keep its search path consistent with
# CMake when the development packages are installed under a local prefix.
set(AI_Z_GTK_PKG_CONFIG_PATH "$ENV{PKG_CONFIG_PATH}" CACHE STRING "pkg-config path for the Linux GUI")
set(ENV{PKG_CONFIG_PATH} "${AI_Z_GTK_PKG_CONFIG_PATH}")
pkg_check_modules(GTK REQUIRED gtk4>=4.14 libadwaita-1>=1.5)
find_program(CARGO_EXECUTABLE cargo HINTS "$ENV{HOME}/.cargo/bin")
if (NOT CARGO_EXECUTABLE)
  message(FATAL_ERROR "The Linux GUI needs Cargo and Rust")
endif()

set(cargo_dir "${CMAKE_BINARY_DIR}/linux-cargo")
set(rust_lib "${cargo_dir}/release/libaiz_linux.a")
file(GLOB rust_sources CONFIGURE_DEPENDS src/*.rs src/*.css)
add_custom_command(OUTPUT "${rust_lib}"
  COMMAND "${CMAKE_COMMAND}" -E env "PKG_CONFIG_PATH=${AI_Z_GTK_PKG_CONFIG_PATH}"
          "${CARGO_EXECUTABLE}" build --release --locked --target-dir "${cargo_dir}"
  DEPENDS Cargo.toml Cargo.lock ${rust_sources} "${PROJECT_SOURCE_DIR}/assets/logo.png"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  VERBATIM)
add_executable(ai-z-gui native/engine.cpp native/connections.cpp native/pages.cpp native/monitoring.cpp "${rust_lib}")
set_target_properties(ai-z-gui PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(ai-z-gui PRIVATE "${PROJECT_SOURCE_DIR}/src/aiz")
target_link_libraries(ai-z-gui PRIVATE "${rust_lib}" aiz-dashboard nlohmann_json::nlohmann_json ${GTK_LINK_LIBRARIES})
add_dependencies(ai-z-gui ai-z-probe)
aiz_warnings(ai-z-gui)
install(TARGETS ai-z-gui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES org.ai_z.AIZ.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${PROJECT_SOURCE_DIR}/assets/logo.png"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps" RENAME org.ai_z.AIZ.png)

if (BUILD_TESTING)
  find_program(GTK4_BROADWAYD gtk4-broadwayd)
  if (GTK4_BROADWAYD)
    add_test(NAME ai-z-linux-gui COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/smoke.sh"
      "$<TARGET_FILE:ai-z-gui>" "${GTK4_BROADWAYD}")
    set_tests_properties(ai-z-linux-gui PROPERTIES TIMEOUT 45)
  endif()
endif()
