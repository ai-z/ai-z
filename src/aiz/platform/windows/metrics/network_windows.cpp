#include <aiz/platform/metrics/network.h>

#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include <string>
#include <memory>

namespace aiz::platform {

static std::string wideToUtf8(const wchar_t* s) {
  if (!s) return {};
  int len = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
  if (len <= 1) return {};
  std::string out(len - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), len, nullptr, nullptr);
  return out;
}

std::optional<NetworkCounters> readNetworkCounters(const std::string& interfaceFilter) {
  MIB_IF_TABLE2* table = nullptr;
  if (GetIfTable2(&table) != NO_ERROR) return std::nullopt;

  const std::unique_ptr<MIB_IF_TABLE2, decltype(&FreeMibTable)> owner(table, FreeMibTable);
  NetworkCounters result{};
  for (ULONG i = 0; i < table->NumEntries; ++i) {
    const MIB_IF_ROW2& row = table->Table[i];

    if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    if (row.OperStatus != IfOperStatusUp) continue;

    if (!interfaceFilter.empty()) {
      const std::string alias = wideToUtf8(row.Alias);
      const std::string desc = wideToUtf8(row.Description);
      if (alias.rfind(interfaceFilter, 0) != 0 && desc.rfind(interfaceFilter, 0) != 0) continue;
    }

    result.add(std::to_string(row.InterfaceLuid.Value), {row.InOctets, row.OutOctets});
  }
  if (result.devices.empty()) return {};
  return result;
}

}  // namespace aiz::platform
