#pragma once

#include "llm_suites.h"
#include "inference_workloads.h"

#include <limits>
#include <stdexcept>

namespace aiz::bench::llm {

// Exactly representable synthetic inputs. The CPU reference derives values
// from the seeds directly, independently of GPU layout and unpacking.
constexpr float levels[]{-1, -0.5f, -0.25f, -0.125f, 0.125f, 0.25f, 0.5f, 1};
constexpr std::uint16_t half[]{0xbc00, 0xb800, 0xb400, 0xb000, 0x3000, 0x3400, 0x3800, 0x3c00};
constexpr std::uint16_t bfloat[]{0xbf80, 0xbf00, 0xbe80, 0xbe00, 0x3e00, 0x3e80, 0x3f00, 0x3f80};

inline unsigned level(unsigned i) { return inferenceSample(i) >> 29; }
inline unsigned scale(unsigned group) { return 1 + inferenceSample(group + 199) % 63; }
inline unsigned minimum(unsigned group) { return inferenceSample(group + 31) % 64; }
inline int q8(unsigned i) { return static_cast<int>(inferenceSample(i + 7) >> 24) - 128; }
inline unsigned q4(unsigned i) { return inferenceSample(i + 7) >> 28; }

inline float weightValue(Format format, unsigned i, unsigned seed = 0) {
  const auto g = i / 32;
  if (format == Format::Q8) return q8(i) * (scale(g) % 2 ? 1.0f / 128 : 1.0f / 64);
  if (format == Format::Q4) return (scale(g) * q4(i)) / 512.0f - minimum(g) / 64.0f;
  return levels[level(i + seed + 7)];
}

// GGML block layouts. Each Q4_K super-block contains eight 32-value groups,
// two half multipliers, 12 bytes of metadata and 128 bytes of codes.
inline std::vector<std::uint8_t> packWeights(Projection p, unsigned seed = 0) {
  const unsigned block = p.format == Format::Q4 ? 256 : p.format == Format::Q8 ? 32 : 1;
  if (!p.cols || !p.depth || p.depth % block || p.depth > std::numeric_limits<unsigned>::max() / 2 / p.cols)
    throw std::invalid_argument("Invalid projection dimensions");
  const unsigned count = p.depth * p.cols;
  std::vector<std::uint8_t> bytes(p.bytes());
  auto store = [&](unsigned offset, std::uint16_t bits) {
    bytes[offset] = static_cast<std::uint8_t>(bits);
    bytes[offset + 1] = static_cast<std::uint8_t>(bits >> 8);
  };
  if (p.format == Format::Q4) {
    for (unsigned i = 0; i < count; i += 256) {
      const auto base = i / 256 * 144;
      store(base, 0x1800);
      store(base + 2, 0x2400);
      auto* s = bytes.data() + base + 4;
      for (unsigned j = 0; j < 4; ++j) {
        const auto g = i / 32 + j;
        s[j] = static_cast<std::uint8_t>(scale(g) | ((scale(g + 4) >> 4) << 6));
        s[j + 4] = static_cast<std::uint8_t>(minimum(g) | ((minimum(g + 4) >> 4) << 6));
        s[j + 8] = static_cast<std::uint8_t>((scale(g + 4) & 15) | ((minimum(g + 4) & 15) << 4));
      }
      for (unsigned k = 0; k < 256; ++k)
        s[12 + k / 64 * 32 + k % 32] |= static_cast<std::uint8_t>(q4(i + k) << (k / 32 % 2 * 4));
    }
  } else if (p.format == Format::Q8) {
    for (unsigned i = 0; i < count; i += 32) {
      const auto base = i / 32 * 34;
      store(base, scale(i / 32) % 2 ? 0x2000 : 0x2400);
      for (unsigned k = 0; k < 32; ++k) bytes[base + 2 + k] = static_cast<std::uint8_t>(q8(i + k));
    }
  } else {
    if (p.format == Format::Float) throw std::invalid_argument("Expected compact weight storage");
    for (unsigned i = 0; i < count; ++i) {
      const auto code = level(i + seed + 7);
      store(i * 2, p.format == Format::Half ? half[code] : bfloat[code]);
    }
  }
  return bytes;
}
}  // namespace aiz::bench::llm
