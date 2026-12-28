#include <aiz/platform/process.h>
#include "process_inventory.h"
#include <bit>
#include <memory>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>

#include <string>
#include <vector>

namespace aiz::platform {
namespace {

static std::uint64_t fileTimeToU64(const FILETIME& ft) {
  return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

static bool getProcessTimesU64(HANDLE hProcess, ProcessInfo& info) {
  FILETIME createTime{}, exitTime{}, kernelTime{}, userTime{};
  if (!GetProcessTimes(hProcess, &createTime, &exitTime, &kernelTime, &userTime)) return false;
  info.startTicks = fileTimeToU64(createTime);
  info.cpuJiffies = fileTimeToU64(kernelTime) + fileTimeToU64(userTime);
  return true;
}

static bool getProcessMemoryBytes(HANDLE hProcess, std::uint64_t& out) {
  PROCESS_MEMORY_COUNTERS pmc{};
  pmc.cb = sizeof(pmc);
  if (!GetProcessMemoryInfo(hProcess, &pmc, sizeof(pmc))) return false;
  out = static_cast<std::uint64_t>(pmc.WorkingSetSize);
  return true;
}

static std::string getProcessImagePath(HANDLE hProcess) {
  char buffer[MAX_PATH] = {};
  DWORD size = static_cast<DWORD>(sizeof(buffer));
  if (QueryFullProcessImageNameA(hProcess, 0, buffer, &size)) {
    return std::string(buffer, size);
  }
  return {};
}

static bool getTokenUserSid(HANDLE token, std::vector<char>& sidOut) {
  DWORD len = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &len);
  if (len == 0) return false;
  sidOut.resize(len);
  if (!GetTokenInformation(token, TokenUser, sidOut.data(), len, &len)) return false;
  return true;
}

static bool getCurrentUserSid(std::vector<char>& sidOut) {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
  const bool ok = getTokenUserSid(token, sidOut);
  CloseHandle(token);
  return ok;
}

static bool sidEqual(const std::vector<char>& a, const std::vector<char>& b) {
  const auto* ta = reinterpret_cast<const TOKEN_USER*>(a.data());
  const auto* tb = reinterpret_cast<const TOKEN_USER*>(b.data());
  if (!ta || !tb) return false;
  return EqualSid(ta->User.Sid, tb->User.Sid) != FALSE;
}

}  // namespace

namespace {
struct CloseWinHandle {
  void operator()(void* handle) const noexcept { CloseHandle(handle); }
};
using OwnedHandle = std::unique_ptr<void, CloseWinHandle>;

std::string utf8(const wchar_t* value, int size) {
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, value, size, nullptr, 0, nullptr, nullptr);
  std::string result(bytes, '\0');
  if (bytes) WideCharToMultiByte(CP_UTF8, 0, value, size, result.data(), bytes, nullptr, nullptr);
  return result;
}
}

std::vector<WindowsProcess> enumerateWindowsProcesses() {
  const auto handle = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (handle == INVALID_HANDLE_VALUE) return {};
  OwnedHandle snapshot(handle);
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  if (!Process32FirstW(snapshot.get(), &entry)) return {};
  std::vector<WindowsProcess> rows;
  std::vector<wchar_t> path(32768);
  do {
    auto& row = rows.emplace_back();
    row.pid = entry.th32ProcessID;
    row.name = utf8(entry.szExeFile, static_cast<int>(wcslen(entry.szExeFile)));
    OwnedHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, row.pid));
    if (!process) continue;  // Toolhelp can still identify inaccessible processes.
    DWORD size = static_cast<DWORD>(path.size());
    if (QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) {
      row.path = utf8(path.data(), static_cast<int>(size));
      row.name = row.path.substr(row.path.find_last_of("\\/") + 1);
      FILETIME created{}, exited{}, kernel{}, user{};
      if (GetProcessTimes(process.get(), &created, &exited, &kernel, &user)) {
        row.created = fileTimeToU64(created);
        row.cpuTicks = fileTimeToU64(kernel) + fileTimeToU64(user);
      }
    }
    uint64_t bytes{};
    if (getProcessMemoryBytes(process.get(), bytes)) row.workingSet = bytes;
    IO_COUNTERS io{};
    if (GetProcessIoCounters(process.get(), &io)) {
      row.readBytes = io.ReadTransferCount;
      row.writeBytes = io.WriteTransferCount;
    }
  } while (Process32NextW(snapshot.get(), &entry));
  return rows;
}

uint32_t endWindowsProcess(uint32_t pid, uint64_t expectedCreation) {
  if (!expectedCreation || !pid || pid == GetCurrentProcessId()) return ERROR_ACCESS_DENIED;
  OwnedHandle process(OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
  if (!process) return GetLastError();
  FILETIME created{}, exited{}, kernel{}, user{};
  if (!GetProcessTimes(process.get(), &created, &exited, &kernel, &user)) return GetLastError();
  if (fileTimeToU64(created) != expectedCreation) return ERROR_NOT_FOUND;
  BOOL critical = TRUE;
  // Some MinGW headers omit IsProcessCritical. Fail closed if the OS cannot
  // confirm the process is safe to terminate.
  using CheckCritical = BOOL(WINAPI*)(HANDLE, PBOOL);
  static const auto check = std::bit_cast<CheckCritical>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsProcessCritical"));
  if (!check || !check(process.get(), &critical) || critical) return ERROR_ACCESS_DENIED;
  return TerminateProcess(process.get(), 1) ? ERROR_SUCCESS : GetLastError();
}

std::vector<ProcessInfo> enumerateUserProcesses() {
  std::vector<ProcessInfo> out;

  std::vector<char> currentSid;
  const bool haveCurrentSid = getCurrentUserSid(currentSid);

  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return out;

  PROCESSENTRY32 pe{};
  pe.dwSize = sizeof(pe);
  if (!Process32First(snap, &pe)) {
    CloseHandle(snap);
    return out;
  }

  do {
    const ProcessId pid = static_cast<ProcessId>(pe.th32ProcessID);
    if (pid == 0) continue;

    if (haveCurrentSid && !isUserProcess(pid)) continue;

    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hProcess) continue;

    ProcessInfo info;
    getProcessTimesU64(hProcess, info);
    getProcessMemoryBytes(hProcess, info.memoryBytes);
    info.pid = pid;
    info.name = pe.szExeFile;
    info.cmdline = getProcessImagePath(hProcess);
    out.push_back(std::move(info));

    CloseHandle(hProcess);
  } while (Process32Next(snap, &pe));

  CloseHandle(snap);
  return out;
}

std::optional<std::uint64_t> readTotalCpuJiffies() {
  FILETIME idleTime{}, kernelTime{}, userTime{};
  if (!GetSystemTimes(&idleTime, &kernelTime, &userTime)) return std::nullopt;
  const std::uint64_t kernel = fileTimeToU64(kernelTime);
  const std::uint64_t user = fileTimeToU64(userTime);
  return kernel + user;
}

bool isUserProcess(ProcessId pid) {
  std::vector<char> currentSid;
  if (!getCurrentUserSid(currentSid)) return false;

  HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!hProcess) return false;

  HANDLE token = nullptr;
  if (!OpenProcessToken(hProcess, TOKEN_QUERY, &token)) {
    CloseHandle(hProcess);
    return false;
  }

  std::vector<char> procSid;
  const bool ok = getTokenUserSid(token, procSid);

  CloseHandle(token);
  CloseHandle(hProcess);

  if (!ok) return false;
  return sidEqual(currentSid, procSid);
}

}  // namespace aiz::platform
