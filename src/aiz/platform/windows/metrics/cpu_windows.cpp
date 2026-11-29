#include <aiz/metrics/cpu_usage.h>
#include <aiz/platform/metrics/cpu.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <map>
#include <string_view>
#include <utility>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

namespace aiz::platform {

static std::uint64_t fileTimeToU64(const FILETIME& ft) {
  return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

std::optional<CpuTimes> readCpuTimes() {
  FILETIME idleTime{}, kernelTime{}, userTime{};
  if (!GetSystemTimes(&idleTime, &kernelTime, &userTime)) return std::nullopt;

  const std::uint64_t idle = fileTimeToU64(idleTime);
  const std::uint64_t kernel = fileTimeToU64(kernelTime);
  const std::uint64_t user = fileTimeToU64(userTime);

  return CpuTimes{idle, kernel + user};
}

}  // namespace aiz::platform

namespace aiz {
namespace {

using ProcessorId = std::pair<unsigned int, unsigned int>;

std::optional<unsigned int> parseProcessorNumber(std::wstring_view text) {
  if (text.empty()) return std::nullopt;
  unsigned int value = 0;
  for (const wchar_t ch : text) {
    if (ch < L'0' || ch > L'9') return std::nullopt;
    const auto digit = static_cast<unsigned int>(ch - L'0');
    if (value > (UINT_MAX - digit) / 10) return std::nullopt;
    value = value * 10 + digit;
  }
  return value;
}

std::optional<ProcessorId> parseProcessorId(std::wstring_view instance) {
  const auto separator = instance.find(L',');
  if (separator == std::wstring_view::npos) return std::nullopt;
  const auto group = parseProcessorNumber(instance.substr(0, separator));
  const auto index = parseProcessorNumber(instance.substr(separator + 1));
  if (!group || !index) return std::nullopt;  // Ignore _Total and group totals.
  return ProcessorId{*group, *index};
}

bool validCounterStatus(DWORD status) {
  return status == PDH_CSTATUS_VALID_DATA || status == PDH_CSTATUS_NEW_DATA;
}

}  // namespace

struct CpuCoreUsageCollector::Impl {
  PDH_HQUERY query = nullptr;
  PDH_HCOUNTER counter = nullptr;
  std::map<ProcessorId, PDH_RAW_COUNTER> previous;
  std::vector<PDH_RAW_COUNTER_ITEM_W> buffer;

  ~Impl() {
    if (query) PdhCloseQuery(query);
  }

  bool collect(DWORD& count) {
    if (!query) {
      if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return false;
      if (PdhAddEnglishCounterW(query, L"\\Processor Information(*)\\% Processor Time", 0, &counter) !=
          ERROR_SUCCESS) {
        PdhCloseQuery(query);
        query = nullptr;
        return false;
      }
    }
    if (PdhCollectQueryData(query) != ERROR_SUCCESS) return false;

    DWORD bytes = 0;
    const auto status = PdhGetRawCounterArrayW(counter, &bytes, &count, nullptr);
    if (status != static_cast<PDH_STATUS>(PDH_MORE_DATA) || bytes == 0) return false;
    buffer.resize((bytes + sizeof(PDH_RAW_COUNTER_ITEM_W) - 1) / sizeof(PDH_RAW_COUNTER_ITEM_W));
    return PdhGetRawCounterArrayW(counter, &bytes, &count, buffer.data()) == ERROR_SUCCESS;
  }
};

CpuCoreUsageCollector::CpuCoreUsageCollector() : impl_(std::make_unique<Impl>()) {}
CpuCoreUsageCollector::~CpuCoreUsageCollector() = default;

std::vector<CpuCoreUsage> CpuCoreUsageCollector::sample() {
  DWORD count = 0;
  if (!impl_->collect(count)) {
    impl_->previous.clear();
    return {};
  }

  std::map<ProcessorId, PDH_RAW_COUNTER> current;
  std::vector<CpuCoreUsage> usage;
  usage.reserve(count);
  for (DWORD i = 0; i < count; ++i) {
    auto& item = impl_->buffer[i];
    if (!item.szName) continue;
    const auto id = parseProcessorId(item.szName);
    if (!id) continue;

    std::optional<double> busy;
    auto& raw = item.RawValue;
    if (validCounterStatus(raw.CStatus)) {
      current.emplace(*id, raw);
      const auto prev = impl_->previous.find(*id);
      if (prev != impl_->previous.end() && raw.FirstValue >= prev->second.FirstValue &&
          raw.SecondValue > prev->second.SecondValue) {
        PDH_FMT_COUNTERVALUE formatted{};
        if (PdhCalculateCounterFromRawValue(impl_->counter, PDH_FMT_DOUBLE, &raw, &prev->second, &formatted) ==
                ERROR_SUCCESS &&
            validCounterStatus(formatted.CStatus) && std::isfinite(formatted.doubleValue)) {
          busy = std::clamp(formatted.doubleValue, 0.0, 100.0);
        }
      }
    }
    usage.push_back({id->first, id->second, busy});
  }
  impl_->previous = std::move(current);
  std::sort(usage.begin(), usage.end(), [](const CpuCoreUsage& a, const CpuCoreUsage& b) {
    return ProcessorId{a.group, a.index} < ProcessorId{b.group, b.index};
  });
  return usage;
}

}  // namespace aiz
