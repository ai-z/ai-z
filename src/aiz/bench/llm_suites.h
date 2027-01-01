#pragma once

#include "benchmark_metric.h"

#include <cstdint>
#include <initializer_list>

namespace aiz::bench::llm {

// Device buffers are opaque (including cl_mem). All allocations live until
// the measurement's backend is destroyed, including after a failed upload.
struct Arg {
  void* buffer{};
  unsigned scalar{};
  Arg(void* ptr) : buffer(ptr) {}
  Arg(unsigned n) : scalar(n) {}
  const void* data() const { return buffer ? static_cast<const void*>(&buffer) : &scalar; }
  std::size_t size() const { return buffer ? sizeof(buffer) : sizeof(scalar); }
};

struct Device {
  virtual ~Device() = default;
  virtual void* allocate(std::size_t bytes) = 0;
  virtual void* pin(std::size_t bytes) = 0;
  // Synchronous commands. During double buffering only the copy worker
  // calls upload, on its own queue. The main thread runs the compute queue.
  virtual void upload(void* dst, const void* src, std::size_t bytes) = 0;
  virtual void read(void* dst, void* src, std::size_t bytes) = 0;
  virtual void launch(const char* name, unsigned groups, std::initializer_list<Arg> args) = 0;

  template<class Array>
  void* input(const Array& data) {
    const auto bytes = data.size() * sizeof(data[0]);
    auto* ptr = allocate(bytes);
    upload(ptr, data.data(), bytes);
    return ptr;
  }
};

enum class Format : unsigned { Half, Bfloat, Q8, Q4, Float };
struct Projection {
  unsigned depth, cols;
  Format format;
  constexpr std::size_t bytes() const {
    const auto n = std::size_t(depth) * cols;
    if (format == Format::Q4) return n / 256 * 144;
    if (format == Format::Q8) return n / 32 * 34;
    return n * (format == Format::Float ? 4 : 2);
  }
};

struct Cache {
  unsigned queries = 32, heads = 8, tokens = 4096, batch = 1, rows = 1;
  bool paged = false, offload = false;
  unsigned pages() const { return tokens / 128; }
  unsigned tiles() const { return offload ? 4 : pages(); }
  std::size_t bytes() const { return std::size_t(batch) * tokens * heads * 128 * 2 * sizeof(std::uint16_t); }
  unsigned vectors() const { return batch * rows * queries; }
};

Projection projection(BenchMetric metric);
Cache cache(BenchMetric metric);
bool needsTransfer(BenchMetric metric);
bool pinned(BenchMetric metric);
std::string unavailable(BenchMetric metric, bool discrete, std::uint64_t limit, bool hasPinned);
BenchResult run(Device& gpu, BenchMetric metric);

}  // namespace aiz::bench::llm
