#include "agent.h"

#include <aiz/config/config.h>
#include <aiz/platform/config_paths.h>

#include <nlohmann/json.hpp>

#include <filesystem>
#include <ostream>

#if defined(AI_Z_PLATFORM_WINDOWS)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace aiz {
namespace {
#include "agent_resources.inc"

std::string utf8(const std::filesystem::path& path) {
  const auto bytes = path.u8string();
  return {bytes.begin(), bytes.end()};
}

std::string executableName() {
#if defined(AI_Z_PLATFORM_WINDOWS)
  std::wstring buffer(32768, L'\0');
  const auto size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (size && size < buffer.size()) return utf8(buffer.substr(0, size));
#elif defined(AI_Z_PLATFORM_LINUX)
  std::error_code ec;
  const auto path = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec) return utf8(path);
#endif
  return "ai-z";
}

}  // namespace

std::string agentPrompt() {
  // Identify this build even if it is portable or a different version is on PATH.
  const auto exe = nlohmann::json(executableName()).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  return "Help me use AI-Z on this machine. Run the executable " + exe +
         " with the arguments `--agent guide` to read its built-in instructions for custom dashboards, "
         "settings and live metrics. Use that same executable for AI-Z commands. "
         "If I haven't specified a task, ask what I want before reading metrics or changing files.";
}

bool printAgentResource(std::string_view name, std::ostream& out) {
  if (name == "guide") out << kGuide;
  else if (name == "schema") out << kSchema;
  else if (name == "prompt") out << agentPrompt() << '\n';
  else if (name == "defaults") Config{}.write(out);
  else if (name == "paths") {
    const auto dir = platform::configDirectory();
    const nlohmann::json paths = {{"config", utf8(dir / "config.ini")}, {"views", utf8(dir / "views")}};
    out << paths.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
  } else return false;
  return true;
}

}  // namespace aiz
