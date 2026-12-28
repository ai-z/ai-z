// SPDX-License-Identifier: MIT
#pragma once

#include "../subprocess.h"
#include "../../../metrics/nvidia_counters.h"

#include <cstring>
#include <type_traits>

namespace aiz::platform::probe {

// Private protocol between two executables from the same build. Reject
// mismatched versions and payload sizes before copying any driver data.
inline constexpr std::uint32_t version = 2;
enum class Operation : std::uint32_t {
  Count, Identity, Device, Aggregate, Pcie, Link, AggregatePcie,
  LibraryVersion, DriverVersion, Specs, Processes, RocmCount, RocmDevice
};

struct Request {
  Operation operation;
  unsigned index = 0;
  nvml::CounterSelection counters{};
  bool traffic = false;
  bool specs = false;
  bool sm = false;
  char pci[32]{};
  std::uint32_t protocol = version;
};
static_assert(std::is_trivially_copyable_v<Request>);

class Client {
public:
  template<class T>
  std::optional<T> get(Request request) {
    static_assert(std::is_trivially_copyable_v<T>);
    auto data = query(request);
    if (data.size() != sizeof(T)) return {};
    T value{};
    std::memcpy(&value, data.data(), data.size());
    return value;
  }

  template<class T>
  std::vector<T> list(Request request) {
    static_assert(std::is_trivially_copyable_v<T>);
    auto data = query(request);
    if (data.empty() || data.size() % sizeof(T)) return {};
    std::vector<T> entries(data.size() / sizeof(T));
    std::memcpy(entries.data(), data.data(), data.size());
    return entries;
  }

  std::optional<std::string> text(Request request);

private:
  Subprocess child_;
  std::vector<std::byte> query(const Request& request);
};

// Only the helper calls these dispatchers. Each answer is sent in full or the
// connection is closed. No driver handles or pointers are passed to the client.
bool serveNvml(const Request& request);
bool serveRocm(const Request& request);
bool reply(const void* data, std::size_t size);

template<class T>
bool reply(const std::optional<T>& value) {
  static_assert(std::is_trivially_copyable_v<T>);
  return value ? reply(&*value, sizeof(T)) : reply(nullptr, 0);
}

inline bool reply(const std::optional<std::string>& value) {
  return value ? reply(value->data(), value->size()) : reply(nullptr, 0);
}

}  // namespace aiz::platform::probe
