#include "tui_widgets.h"

#include <aiz/hw/hardware_info.h>
#include <aiz/i18n.h>

#include <algorithm>
#include <charconv>
#include <string_view>

namespace aiz {
namespace {

using i18n::MsgId;
std::wstring label(MsgId id) { return std::wstring(i18n::tr(id)); }
int width(std::wstring_view s) { return static_cast<int>(textWidth(s)); }

bool missing(std::string_view s) {
  return s.empty() || s == "--" || s == "unknown" || s == "N/A" || s == "not available" ||
         s.starts_with("unavailable");
}

std::wstring display(std::string_view s) {
  return missing(s) && !s.starts_with("unavailable (") ? label(MsgId::BenchUnavailable) : wideText(s);
}

void add(HardwareSection& section, std::wstring name, std::string_view value, bool detail = false) {
  section.fields.push_back({std::move(name), display(value), detail || missing(value)});
}

std::pair<std::string_view, std::string_view> split(std::string_view line) {
  while (line.starts_with(' ')) line.remove_prefix(1);
  const auto sep = line.find(": ");
  if (sep == line.npos) return {{}, line};
  return {line.substr(0, sep), line.substr(sep + 2)};
}

void addVideoMemory(HardwareSection& gpu, std::string_view value) {
  const bool shared = value.ends_with(" (Shared)");
  if (shared || value.ends_with(" (Dedicated)")) value = value.substr(0, value.rfind(" ("));
  add(gpu, shared ? label(MsgId::HwShared) : L"VRAM", value);
  auto& size = gpu.fields.back().value;
  if (size.ends_with(L"G")) size.replace(size.size() - 1, 1, L" GiB");
}

std::wstring linkText(std::string_view value, std::string_view current = {}) {
  const auto sep = value.find("x@");
  if (sep == value.npos) return display(value);
  const auto generation = value.substr(sep + 2);
  const auto sameGen = current.ends_with("x@" + std::string(generation));
  return (sameGen ? L"" : wideText(generation) + L" ") + L"\u00d7" + wideText(value.substr(0, sep));
}

// The probe supplies per-device properties as indented report lines on both
// platforms. Interpret just these lines once, retaining new fields in Details.
void deviceFields(HardwareSection& device, std::vector<std::pair<std::string_view, std::string_view>> fields) {
  struct Property {
    std::string_view key;
    MsgId name;
    bool detail = false;
  };
  static constexpr Property properties[] = {
      {"Architecture", MsgId::HwArch}, {"CUDA Cores", MsgId::HwCudaCores},
      {"Compute units", MsgId::HwComputeUnits}, {"Memory type", MsgId::HwMemoryType}, {"Memory bus", MsgId::HwBus},
      {"Execution units", MsgId::HwExecutionUnits}, {"Engines", MsgId::HwEngines},
      {"Memory regions", MsgId::HwMemoryRegions},
      {"Memory vendor", MsgId::HwMemoryVendor, true},
      {"Max Memory Bandwidth", MsgId::HwBandwidth},
      {"Max Memory Bandwidth (est.)", MsgId::HwBandwidth}, {"PCIe", MsgId::HwLink},
      {"Power limit", MsgId::HwPowerLimit}, {"Max Power Limit", MsgId::HwPower},
      {"Peak Performance", MsgId::HwPeak},
      {"Driver", MsgId::HwDriver}, {"Driver Version", MsgId::HwDriver},
      {"SM", MsgId::HwCompute, true}, {"SM count", MsgId::HwSms, true},
      {"Tensor cores", MsgId::HwTensorCores, true}, {"RT cores", MsgId::HwRtCores, true},
      {"Max Graphics Clock", MsgId::HwGpuClock, true}, {"Max Memory Clock", MsgId::HwMemClock, true},
      {"Min Graphics Clock", MsgId::HwMinGpuClock, true},
      {"Max Memory Transfer Rate", MsgId::HwTransfer, true}, {"Max Memory Data Rate", MsgId::HwDataRate, true},
      {"Max Memory Data Rate (est.)", MsgId::HwDataRate, true}, {"Power range", MsgId::HwPowerRange, true},
      {"PCI address", MsgId::HwPci, true}, {"Device ID", MsgId::HwDeviceId, true}};
  std::string_view maxLink;
  bool hasDataRate = false;
  for (const auto& [key, value] : fields) {
    if (key == "PCIe max") maxLink = value;
    if (key == "Max Memory Data Rate" && !missing(value)) hasDataRate = true;
    if (key == "L2 cache" || key == "L3 cache")
      add(device, wideText(key.substr(0, 2)) + L" " + label(MsgId::HwCache), value);
    if (key == "Native tensor inputs") device.nativeTensorInputs = wideText(value);
  }
  for (const auto& prop : properties) {
    auto it = std::find_if(fields.begin(), fields.end(), [&](const auto& pair) { return pair.first == prop.key; });
    if (it == fields.end()) continue;
    // The full report also gives the same rate in MT/s.
    if (prop.name == MsgId::HwTransfer && hasDataRate) {
      fields.erase(it);
      continue;
    }
    const auto value = it->second;
    add(device, label(prop.name), value, prop.detail);
    auto& shown = device.fields.back().value;
    if (prop.key.ends_with("(est.)") && !missing(value)) shown += L" " + label(MsgId::HwEstimate);
    if (prop.name == MsgId::HwLink && !missing(value)) {
      shown = linkText(value);
      if (!missing(maxLink)) {
        shown += L" (" + label(MsgId::HwMax) + L" " + linkText(maxLink, value) + L")";
        maxLink = {};
      }
    }
    if (prop.name == MsgId::HwCudaCores && value.find_first_not_of("0123456789") == value.npos) {
      for (int at = static_cast<int>(shown.size()) - 3; at > 0; at -= 3) shown.insert(at, 1, L',');
    }
    fields.erase(it);
  }
  if (!missing(maxLink)) device.fields.push_back({label(MsgId::HwMaxLink), linkText(maxLink)});
  for (const auto& [key, value] : fields) {
    if (key == "L2 cache" || key == "L3 cache" || key == "PCIe max" || key == "Native tensor inputs") continue;
    if (key == "AV1") {
      const auto support = value == "Encode + decode" ? MsgId::HwAv1Both :
                           value == "Decode only" ? MsgId::HwAv1Decode : MsgId::HwUnsupported;
      device.fields.push_back({L"AV1", label(support), true});
    } else {
      add(device, wideText(key), value, true);
    }
  }
}

void addDevices(std::vector<HardwareSection>& sections, const std::vector<std::string>& lines,
                std::string_view prefix) {
  std::vector<std::pair<std::string_view, std::string_view>> fields;
  HardwareSection* current = nullptr;
  for (const auto& line : lines) {
    const auto [key, value] = split(line);
    if (key.starts_with(prefix) && key.size() > prefix.size() &&
        key.find_first_not_of("0123456789", prefix.size()) == key.npos) {
      if (current) deviceFields(*current, std::move(fields));
      fields.clear();
      current = &sections.emplace_back();
      current->label = wideText(prefix) + L" " + wideText(key.substr(prefix.size()));
      current->name = display(value);
    } else if (current) {
      if (key == "Memory" && prefix == "GPU") addVideoMemory(*current, value);
      else fields.emplace_back(key, value);
    }
  }
  if (current) deviceFields(*current, std::move(fields));
}

// Linux cache sizes use binary units and can include separate data and
// instruction caches, e.g. "32K (d) + 32K (i)".
std::string cacheSize(std::string_view size) {
  const auto separator = size.find(" + ");
  if (separator != size.npos)
    return cacheSize(size.substr(0, separator)) + " + " + cacheSize(size.substr(separator + 3));
  unsigned amount = 0;
  const auto end = size.data() + size.size();
  const auto [unit, error] = std::from_chars(size.data(), end, amount);
  if (error != std::errc{} || unit == end || (unit + 1 != end && unit[1] != ' ')) return std::string(size);
  if (*unit != 'K' && *unit != 'M') return std::string(size);
  const bool convert = *unit == 'K' && amount >= 1024 && amount % 1024 == 0;
  return std::to_string(convert ? amount / 1024 : amount) +
         (convert || *unit == 'M' ? " MiB" : " KiB") + std::string(unit + 1, end);
}

HardwareSection processor(const HardwareInfo& hw) {
  HardwareSection cpu;
  cpu.label = L"CPU";
  cpu.name = display(hw.cpuName);
  const auto suffix = L" " + wideText(hw.cpuPhysicalCores) + L"-Core Processor";
  if (cpu.name.ends_with(suffix)) cpu.name.resize(cpu.name.size() - suffix.size());
  const std::string_view ram = hw.ramSummary;
  constexpr std::string_view speedKey = " (speed: ", channelsKey = ", channels: ";
  const auto speed = ram.find(speedKey);
  const auto channels = ram.find(channelsKey);
  const bool hasDetails = speed != ram.npos && channels != ram.npos &&
                          channels >= speed + speedKey.size() && ram.ends_with(')');
  add(cpu, L"RAM", hasDetails ? ram.substr(0, speed) : ram);
  add(cpu, label(MsgId::HwCores), hw.cpuPhysicalCores);
  add(cpu, label(MsgId::HwThreads), hw.cpuLogicalCores);
  const auto cache = L" " + label(MsgId::HwCache);
  add(cpu, L"L1" + cache, cacheSize(hw.cpuCacheL1), true);
  add(cpu, L"L2" + cache, cacheSize(hw.cpuCacheL2), true);
  add(cpu, L"L3" + cache, cacheSize(hw.cpuCacheL3), true);
  if (hasDetails) {
    const auto speedStart = speed + speedKey.size(), channelsStart = channels + channelsKey.size();
    add(cpu, label(MsgId::HwRamSpeed), ram.substr(speedStart, channels - speedStart), true);
    add(cpu, label(MsgId::HwChannels), ram.substr(channelsStart, ram.size() - channelsStart - 1), true);
  }
  add(cpu, label(MsgId::HwInstructions), hw.cpuInstructions, true);
  return cpu;
}

HardwareSection systemInfo(const HardwareInfo& hw, const std::vector<std::string>& report) {
  HardwareSection system;
  system.label = label(MsgId::HwSystem);
  system.name = display(hw.osPretty);
  auto driver = hw.gpuDriver;
  if (driver.starts_with("nvidia ")) driver.replace(0, 6, "NVIDIA");
  add(system, label(MsgId::HwGpuDriver), driver);
  add(system, label(MsgId::HwCuda), hw.cudaVersion);
  add(system, L"ROCm", hw.rocmVersion);
  add(system, label(MsgId::HwVulkanLoader), hw.vulkanVersion);
  const std::string_view opencl = hw.openclVersion;
  const auto build = opencl.find(" (");
  if (build != opencl.npos && opencl.ends_with(')') && opencl.find(" | ") == opencl.npos) {
    add(system, label(MsgId::HwOpenClPlatform), opencl.substr(0, build));
    add(system, label(MsgId::HwOpenClBuild), opencl.substr(build + 2, opencl.size() - build - 3), true);
  } else {
    add(system, label(MsgId::HwOpenClPlatform), opencl);
  }
  add(system, label(MsgId::HwKernel), hw.kernelVersion, true);
  add(system, L"NVML", hw.nvmlVersion, true);
  // Windows reports these diagnostics only in the formatted output.
  for (const auto& line : report) {
    const auto [key, value] = split(line);
    if (key == "ADLX" || key == "IGCL") add(system, wideText(key), value, true);
  }
  return system;
}

}  // namespace

void updateHardwareView(TuiState& state, const HardwareInfo& info) {
  auto& view = state.hardware;
  std::vector<HardwareSection> sections;
  addDevices(sections, info.perGpuLines, "GPU");
  if (sections.empty() && (!missing(info.gpuName) || !missing(info.vramSummary))) {
    auto& gpu = sections.emplace_back();
    gpu.label = L"GPU 0";
    gpu.name = display(info.gpuName);
    addVideoMemory(gpu, info.vramSummary);
  }
  addDevices(sections, info.perNpuLines, "NPU");
  if (info.perNpuLines.empty() && !missing(info.npuSummary)) {
    auto& npu = sections.emplace_back();
    npu.label = L"NPU 0";
    npu.name = wideText(info.npuSummary);
  }
  sections.push_back(processor(info));
  sections.push_back(systemInfo(info, state.hardwareLines));
  if (!info.perDiskLines.empty() || !info.perNicLines.empty()) {
    auto& io = sections.emplace_back();
    io.label = L"I/O";
    io.name = label(MsgId::HwDevices);
    auto devices = [&](const auto& lines, MsgId name, std::string_view prefix) {
      for (const auto& line : lines) {
        const auto [key, value] = split(line);
        const auto id = key.starts_with(prefix) ? key.substr(prefix.size()) : key;
        add(io, label(name) + L" " + wideText(id), value);
      }
    };
    devices(info.perDiskLines, MsgId::HwDisk, "Disk");
    devices(info.perNicLines, MsgId::HwNetwork, "NIC");
  }

  // Refresh can add or remove devices. Keep the same section selected when possible.
  int selected = 0;
  for (int i = 0; i < static_cast<int>(sections.size()); ++i) {
    auto& section = sections[i];
    auto old = std::find_if(view.sections.begin(), view.sections.end(),
                            [&](const auto& s) { return s.label == section.label; });
    if (old == view.sections.end()) continue;
    section.collapsed = old->collapsed;
    if (old - view.sections.begin() == view.selected) selected = i;
  }
  view.selected = selected;
  view.sections = std::move(sections);
}

namespace {

struct Run {
  int x;
  std::wstring text;
  Style style;
};

struct Range {
  int start, end;
};

bool foldable(const HardwareSection& section, bool details) {
  return (details && !section.nativeTensorInputs.empty()) ||
         std::any_of(section.fields.begin(), section.fields.end(),
                     [details](const auto& field) { return details || !field.detail; });
}

// An emulated shader benchmark says nothing about the hardware's matrix
// instructions. Only show completed results belonging to this adapter.
std::wstring emulatedTests(const BenchmarkView& benchmarks, const HardwareSection& section) {
  std::wstring result;
  std::lock_guard lock(benchmarks.mutex);
  for (const auto& device : benchmarks.devices) {
    if (wideText(device.label) != section.label || wideText(device.name) != section.name) continue;
    for (const auto& test : device.tests) {
      if (!test.result || !test.result->ok || !test.result->emulated) continue;
      if (!result.empty()) result += L", ";
      result += wideText(test.title);
    }
  }
  return result;
}

// Layout is shared by navigation and painting. Count terminal rows after
// wrapping, so even a single section taller than the screen is browsable.
struct Layout {
  int top, room;
  int span, margin, columns, columnWidth, end, indent;
  int xOrigin = 0, y = 0;
  std::vector<std::vector<Run>> lines;
  std::vector<Range> rows;
  int selectedRow;
  int first = 0;
  int count() const { return static_cast<int>(lines.size()); }
  int lastPage() const { return std::max(0, count() - room); }
  int columnStart(int col) const { return margin + col * (columnWidth + 2); }

  void nextLine() {
    if (++y == count()) lines.emplace_back();
  }

  void put(int x, std::wstring text, Style style) {
    lines[y].push_back({xOrigin + x, std::move(text), style});
  }

  void wrap(int x, std::wstring_view text, Style style) {
    const int available = std::max(1, end - x);
    while (!text.empty()) {
      put(x, takeWrappedLine(text, available), style);
      if (!text.empty()) nextLine();
    }
  }

  void header(const HardwareSection& section, bool selected, bool canFold) {
    const int left = indent == 3 ? 1 : 0;
    const auto arrow = canFold ? (section.collapsed ? L"\u25b8 " : L"\u25be ") : L"  ";
    const auto tag = arrow + section.label;
    const int afterTag = left + width(tag);
    put(left, tag, selected ? Style::FooterBlock : Style::Section);
    const int nameX = std::max(afterTag + 2, end >= 45 ? 11 : 0);
    const int nameEnd = nameX + width(section.name);
    const bool fits = nameEnd <= end;
    if (fits) put(nameX, section.name, Style::Default);
    const int lineStart = (fits ? nameEnd : afterTag) + 1;
    if (lineStart < end) put(lineStart, std::wstring(end - lineStart, L'\u2500'), Style::Muted);
    if (!fits) {
      nextLine();
      wrap(indent, section.name, Style::Default);
    }
  }

  void fields(const HardwareSection& section, bool details, const BenchmarkView& benchmarks) {
    const int column = (end - indent + 2) / 2;
    const int labelWidth = end >= 35 ? 16 : 0;
    bool pending = false;
    auto field = [&](const std::wstring& name, const std::wstring& value) {
      const int offset = std::max(labelWidth, width(name) + 1);
      const bool half = end >= 70 && offset + width(value) <= column - 2;
      const bool second = half && pending;
      if (!second) nextLine();
      const int x = indent + (second ? column : 0);
      if (x + offset + 6 > end) {
        wrap(x, name, Style::Muted);
        nextLine();
        wrap(x, value, Style::Default);
      } else {
        put(x, name, Style::Muted);
        wrap(x + offset, value, Style::Default);
      }
      pending = half && !second;
    };
    for (const auto& item : section.fields)
      if (details || !item.detail) field(item.label, item.value);
    if (!details || !section.label.starts_with(L"GPU ")) return;
    const auto emulated = emulatedTests(benchmarks, section);
    if (section.nativeTensorInputs.empty() && emulated.empty()) return;
    nextLine();
    wrap(indent, label(MsgId::HwAi), Style::Section);
    pending = false;
    if (!section.nativeTensorInputs.empty()) field(label(MsgId::HwNative), section.nativeTensorInputs);
    if (!emulated.empty()) field(label(MsgId::HwEmulated), emulated);
  }

  Layout(const HardwareView& view, const BenchmarkView& benchmarks, Viewport vp)
      : top(vp.height >= 15 ? 2 : 1), room(std::max(1, vp.height - top - 1)),
        span(std::min(120, vp.width)), margin((vp.width - span) / 2), columns(span >= 96 ? 2 : 1),
        columnWidth(columns == 2 ? (span - 2) / 2 : span),
        end(std::max(1, columnWidth - 1)), indent(columnWidth >= 20 ? 3 : 0),
        selectedRow(view.selected / columns) {
    // Both sections start at the same height. The taller one sets the next
    // row's position, including wrapped names and multiline values.
    for (int i = 0; i < static_cast<int>(view.sections.size()); ++i) {
      const auto& section = view.sections[i];
      const int col = i % columns;
      if (col == 0) {
        if (i && vp.height >= 15) lines.emplace_back();
        rows.push_back({count(), 0});
        lines.emplace_back();
      }
      xOrigin = columnStart(col);
      y = rows.back().start;
      header(section, view.selected == i, foldable(section, view.details));
      if (!section.collapsed) fields(section, view.details, benchmarks);
      rows.back().end = count();
    }
    if (rows.empty()) return;
    // Keep the entire selection visible when it fits. Otherwise allow
    // scrolling from its first line through its last line.
    const auto [start, stop] = rows[selectedRow];
    const int low = std::min(start, std::max(0, stop - room));
    const int high = std::min(lastPage(), std::max(start, stop - room));
    first = std::clamp(view.scroll, low, high);
  }
};

void title(Frame& out, const HardwareView& view, const Layout& layout) {
  const auto action = label(view.details ? MsgId::BenchSummary : MsgId::BenchDetails);
  const int detailsX = std::max(0, layout.span - width(action) - 5);
  const bool continued = !layout.rows.empty() && layout.first > layout.rows[layout.selectedRow].start;
  const int left = layout.margin;
  if (detailsX >= 16) {
    drawText(out, left + 1, 0, L"AI-Z", Style::Hot);
    if (continued) {
      // Keep both labels visible while scrolling through a tall pair.
      for (int col = 0; col < layout.columns; ++col) {
        const int index = layout.selectedRow * layout.columns + col;
        if (index >= static_cast<int>(view.sections.size())) break;
        const int x = layout.columnStart(col) + (col == 0 ? 7 : 3);
        drawText(out, x, 0, view.sections[index].label, index == view.selected ? Style::FooterBlock : Style::Section);
      }
    } else {
      drawText(out, left + 7, 0, label(MsgId::ScreenHardwareTitle), Style::Section);
    }
  }
  const auto refresh = label(view.refreshing ? MsgId::HwRefreshing : MsgId::HwRefresh);
  const int refreshX = detailsX - width(refresh) - 7;
  const bool showRefresh = refreshX >= 18;
  if (showRefresh) {
    if (!view.refreshing) drawText(out, left + refreshX, 0, L"[R]", Style::Hot);
    drawText(out, left + refreshX + 4, 0, refresh, Style::Default);
  }
  drawText(out, left + detailsX, 0, L"[D]", Style::Hot);
  drawText(out, left + detailsX + 4, 0, action, Style::Default);
}

void footer(Frame& out, const HardwareView& view, const Layout& layout) {
  const int y = out.height - 1;
  const int gap = out.width < 65 ? 2 : 4;
  int x = layout.margin + 1;
  int limit = layout.margin + layout.span;
  auto key = [&](const std::wstring& shortcut, MsgId id) {
    const auto name = label(id);
    const int space = width(shortcut) + 1 + width(name);
    if (x + space > limit) return;
    drawText(out, x, y, shortcut, Style::Hot);
    drawText(out, x + width(shortcut) + 1, y, name, Style::Default);
    x += space + gap;
  };
  const bool overflow = layout.lastPage() > 0;
  const auto range = std::to_wstring(layout.first + 1) + L"-" +
                     std::to_wstring(std::min(layout.count(), layout.first + layout.room)) +
                     L"/" + std::to_wstring(layout.count());
  if (overflow && out.width >= 34) {
    limit -= width(range) + 1;
    drawText(out, limit, y, range, Style::Muted);
  }
  const int backSpace = 4 + width(label(MsgId::BenchBack)) + gap;
  limit -= backSpace;
  if (!view.sections.empty()) {
    const auto& s = view.sections[view.selected];
    if (limit >= 25 + gap) {
      key(layout.columns == 2 ? L"\u2190\u2191\u2193\u2192" : L"\u2191\u2193", MsgId::BenchSelect);
    } else if (limit >= 19) {
      drawText(out, x, y, L"\u2191\u2193", Style::Hot);
      x += 2 + gap;
    }
    if (foldable(s, view.details)) key(L"Space", s.collapsed ? MsgId::BenchExpand : MsgId::BenchFold);
    if (overflow) key(L"PgUp/PgDn", MsgId::HwScroll);
  }
  limit += backSpace;
  key(L"Esc", MsgId::BenchBack);
}

}  // namespace

void handleHardwareCommand(TuiState& state, Command cmd, const Viewport& vp) {
  auto& view = state.hardware;
  if (cmd == Command::HardwareDetails) {
    view.details = !view.details;
    view.scroll = 0;
    return;
  }
  if (view.sections.empty()) return;
  const Layout layout(view, state.benchmarks, vp.width > 0 && vp.height > 0 ? vp : Viewport{80, 24});
  int row = layout.selectedRow;
  const auto [start, end] = layout.rows[row];
  const int last = static_cast<int>(layout.rows.size()) - 1;
  const int lastSection = static_cast<int>(view.sections.size()) - 1;
  const int col = view.selected % layout.columns;
  view.scroll = layout.first;
  if (layout.columns == 2 && (cmd == Command::Left || cmd == Command::Right)) {
    const int target = row * layout.columns + (cmd == Command::Right ? 1 : 0);
    if (target <= lastSection) view.selected = target;
    return;
  }
  auto& section = view.sections[view.selected];
  if (cmd == Command::Activate || cmd == Command::Toggle || cmd == Command::Left || cmd == Command::Right) {
    if (foldable(section, view.details)) {
      section.collapsed = cmd == Command::Left || (cmd != Command::Right && !section.collapsed);
      view.scroll = 0;
    }
    return;
  }
  if (cmd == Command::Down) {
    if (end > layout.first + layout.room) ++view.scroll;
    else if (row < last) ++row;
  } else if (cmd == Command::Up) {
    if (start < layout.first) --view.scroll;
    else if (row > 0) --row;
  } else if (cmd == Command::HardwarePageDown) {
    view.scroll = std::min(layout.lastPage(), layout.first + layout.room);
    if (view.scroll == layout.lastPage()) row = last;
    while (row < last && layout.rows[row].end <= view.scroll) ++row;
  } else if (cmd == Command::HardwarePageUp) {
    view.scroll = std::max(0, layout.first - layout.room);
    if (view.scroll == 0) row = 0;
    while (row > 0 && layout.rows[row].start >= view.scroll + layout.room) --row;
  }
  view.selected = std::min(lastSection, row * layout.columns + col);
}

void renderHardware(Frame& out, const TuiState& state) {
  const auto& view = state.hardware;
  const Layout layout(view, state.benchmarks, {out.width, out.height});
  title(out, view, layout);
  if (out.height < 2) return;
  footer(out, view, layout);
  if (out.height < 3) return;
  if (view.sections.empty()) {
    drawText(out, layout.margin + 1, layout.top,
             label(view.refreshing ? MsgId::HwRefreshing : MsgId::BenchUnavailable), Style::Muted);
    return;
  }
  for (int i = 0; i < layout.room && layout.first + i < layout.count(); ++i) {
    for (const auto& run : layout.lines[layout.first + i])
      drawText(out, run.x, layout.top + i, run.text, run.style);
  }
}

}  // namespace aiz
