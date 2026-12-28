#pragma once

#include "test_framework.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

struct TestDirectory {
  std::filesystem::path root = std::filesystem::temp_directory_path() /
      ("ai-z-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

  TestDirectory() { REQUIRE(std::filesystem::create_directory(root)); }
  TestDirectory(const TestDirectory&) = delete;
  TestDirectory& operator=(const TestDirectory&) = delete;
  ~TestDirectory() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }

  void write(const std::filesystem::path& file, const std::string& data) const {
    std::filesystem::create_directories((root / file).parent_path());
    std::ofstream output(root / file);
    output << data;
    REQUIRE(output.good());
  }
};
