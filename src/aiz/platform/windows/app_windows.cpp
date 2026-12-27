#include <aiz/app.h>
#include "../../benchmark_cli.h"
#include "../../dmon.h"

#include <windows.h>

#include <charconv>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>

namespace aiz {
namespace {

bool meetsWindowsMinimum() {
  char build[16]{};
  DWORD bytes = sizeof(build);
  if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                   "CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &bytes) != ERROR_SUCCESS)
    return false;
  const std::string_view text(build);
  unsigned number = 0;
  const auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, number);
  return parsed.ec == std::errc{} && parsed.ptr == end && number >= 22000;
}

int launchGui() {
  std::wstring executable(MAX_PATH, L'\0');
  for (;;) {
    const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length == 0) {
      std::cerr << "ai-z: could not locate the launcher.\n";
      return 1;
    }
    if (length < executable.size()) {
      executable.resize(length);
      break;
    }
    executable.resize(executable.size() * 2);
  }

  const auto directory = std::filesystem::path(executable).parent_path() / L"gui";
  const auto gui = directory / L"Aiz.Gui.exe";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  auto commandLine = L"\"" + gui.native() + L"\"";
  if (!CreateProcessW(gui.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &startup, &process)) {
    const auto error = GetLastError();
    std::cerr << "ai-z: could not start the experimental Windows 11 GUI ("
              << std::system_category().message(error) << ").\n"
                 "Install or extract the full Windows package with gui\\Aiz.Gui.exe beside the launcher.\n"
                 "Terminal commands: ai-z dmon, ai-z benchmark.\n";
    return 1;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return 0;
}

}  // namespace

int App::run(int argc, char** argv) {
  if (!meetsWindowsMinimum()) {
    std::cerr << "AI-Z requires Windows 11 (build 22000 or later).\n";
    return 1;
  }
  if (argc == 1) return launchGui();
  const std::string_view command(argv[1]);
  if (command == "dmon") return dmon::run(argc - 2, argv + 2);
  if (command == "benchmark") return cli::runBenchmark(argc - 2, argv + 2);
  std::cerr << "Usage: ai-z                  Open the experimental Windows 11 GUI\n"
               "       ai-z dmon [options]   Stream GPU readings in the terminal\n"
               "       ai-z benchmark [--lang TAG]   Run benchmarks in the terminal\n";
  return 1;
}

}  // namespace aiz
