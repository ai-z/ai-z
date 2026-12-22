#pragma once

#include <iosfwd>
#include <string>
#include <string_view>

namespace aiz {

std::string agentPrompt();
bool printAgentResource(std::string_view name, std::ostream& out);

}  // namespace aiz
