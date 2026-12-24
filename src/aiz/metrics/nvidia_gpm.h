#pragma once

#include <functional>
#include <optional>

namespace aiz {

// One sampler per adapter, called from the GPU polling thread. An empty
// function means the device or driver does not expose GPM.
using NvmlSmSampler = std::function<std::optional<double>()>;
NvmlSmSampler makeNvmlSmSampler(unsigned int index);

}  // namespace aiz
