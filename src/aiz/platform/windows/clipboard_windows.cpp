#include "../clipboard.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace aiz::platform {

CopyResult copyToClipboard(std::string_view text) {
  const auto length = static_cast<int>(text.size());
  const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
  if (chars <= 0) return CopyResult::Unavailable;
  const auto memory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<SIZE_T>(chars) + 1) * sizeof(wchar_t));
  if (!memory) return CopyResult::Unavailable;

  auto* buffer = static_cast<wchar_t*>(GlobalLock(memory));
  if (buffer) {
    const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, buffer, chars);
    buffer[written] = L'\0';
    GlobalUnlock(memory);
    if (written == chars && OpenClipboard(GetConsoleWindow())) {
      const bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
      CloseClipboard();
      if (copied) return CopyResult::Copied;  // The clipboard now owns memory.
    }
  }
  GlobalFree(memory);
  return CopyResult::Unavailable;
}

}  // namespace aiz::platform
