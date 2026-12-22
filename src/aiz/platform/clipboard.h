#pragma once

#include <string_view>

namespace aiz::platform {

enum class CopyResult { Copied, TerminalRequest, Unavailable };
CopyResult copyToClipboard(std::string_view text);

}  // namespace aiz::platform
