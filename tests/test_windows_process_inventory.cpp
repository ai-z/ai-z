#include "test_framework.h"
#include "../src/aiz/platform/windows/process_inventory.h"
#include "../src/aiz/platform/windows/process_sampler.h"
#include <algorithm>
#include <windows.h>

TEST_CASE("Windows process actions check creation time on the target handle") {
  wchar_t exe[32768]{};
  REQUIRE(GetModuleFileNameW(nullptr, exe, 32768) > 0);
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION child{};
  REQUIRE(CreateProcessW(exe, nullptr, nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                         nullptr, nullptr, &startup, &child));
  struct Cleanup {
    PROCESS_INFORMATION& p;
    ~Cleanup() {
      TerminateProcess(p.hProcess, 0);
      WaitForSingleObject(p.hProcess, 5000);
      CloseHandle(p.hThread);
      CloseHandle(p.hProcess);
    }
  } cleanup{child};

  auto rows = aiz::platform::enumerateWindowsProcesses();
  auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& p) { return p.pid == child.dwProcessId; });
  REQUIRE(row != rows.end());
  REQUIRE(row->created.has_value());
  REQUIRE(!row->path.empty());
  REQUIRE(row->name == row->path.substr(row->path.find_last_of("\\/") + 1));
  REQUIRE(aiz::platform::endWindowsProcess(row->pid, *row->created + 1) == ERROR_NOT_FOUND);
  REQUIRE(WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT);
  REQUIRE(aiz::platform::endWindowsProcess(row->pid, *row->created) == ERROR_SUCCESS);
  REQUIRE(WaitForSingleObject(child.hProcess, 5000) == WAIT_OBJECT_0);
  REQUIRE(aiz::platform::endWindowsProcess(GetCurrentProcessId(), *row->created) == ERROR_ACCESS_DENIED);
}

TEST_CASE("Process CPU is normalized across all Windows processor groups") {
  REQUIRE(aiz::platform::processCpuPercent(640000000, 1.0, 128) == 50.0);
  REQUIRE(aiz::platform::processCpuPercent(1280000000, 1.0, 128) == 100.0);
  REQUIRE(!aiz::platform::processCpuPercent(1, 0, 128));
}
