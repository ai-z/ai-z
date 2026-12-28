#pragma once

#include <windows.h>
#include <string>
#include <string_view>

namespace aiz::platform {

inline std::string wideToUtf8(std::wstring_view text) {
  if (text.empty()) return {};
  const auto size = static_cast<int>(text.size());
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr);
  if (!bytes) return {};
  std::string out(bytes, '\0');
  if (!WideCharToMultiByte(CP_UTF8, 0, text.data(), size, out.data(), bytes, nullptr, nullptr)) return {};
  return out;
}

}  // namespace aiz::platform
