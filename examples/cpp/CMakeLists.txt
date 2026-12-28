cmake_minimum_required(VERSION 3.16)
project(aiz_sample LANGUAGES CXX)
find_package(aiz CONFIG REQUIRED)

add_executable(sample main.cpp)
target_link_libraries(sample PRIVATE aiz::sdk)
if (TARGET aiz::ai-z-probe)
  add_custom_command(TARGET sample POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:aiz::ai-z-probe> $<TARGET_FILE_DIR:sample> VERBATIM)
endif()
