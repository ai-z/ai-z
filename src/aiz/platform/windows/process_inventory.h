#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aiz::platform {
struct WindowsProcess {
  uint32_t pid = 0;
  std::string name;
  std::string path;
  std::optional<uint64_t> created, cpuTicks, workingSet, readBytes, writeBytes;
};

std::vector<WindowsProcess> enumerateWindowsProcesses();
// Returns a Win32 error code, or ERROR_SUCCESS on termination.
uint32_t endWindowsProcess(uint32_t pid, uint64_t expectedCreation);
}
