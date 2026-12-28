#pragma once

#include <filesystem>
#include <string_view>

namespace aiz::platform {

// Stage beside the destination. A failed write or replacement leaves the old file intact.
bool writeFileAtomically(const std::filesystem::path& path, std::string_view data);

}  // namespace aiz::platform
