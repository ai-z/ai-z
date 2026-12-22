#include "nvidia_specs.h"

#include "../bench/gpu_devices.h"
#include <aiz/dyn/cuda.h>
#include <aiz/metrics/nvidia_nvml.h>

#include <iomanip>
#include <sstream>
#include <string_view>

namespace aiz::hw {
namespace {

static std::optional<unsigned int> cudaCoresPerSm(unsigned int major, unsigned int minor) {
  // Best-effort mapping from CUDA compute capability to FP32 "CUDA cores" per SM.
  // Only used on drivers without a direct CUDA core count.
  // If an unknown/unsupported architecture is encountered, return nullopt.
  switch (major) {
    case 2:  // Fermi
      return (minor == 1) ? 48u : 32u;
    case 3:  // Kepler
      return 192u;
    case 5:  // Maxwell
      return 128u;
    case 6:  // Pascal
      return (minor == 0) ? 64u : 128u;
    case 7:  // Volta/Turing
      return 64u;
    case 8:  // Ampere/Ada
      if (minor == 0) return 64u;  // A100-class
      if (minor == 6 || minor == 7 || minor == 9) return 128u;  // GA10x/Orin/Ada
      return std::nullopt;
    case 9:  // Hopper
      return 128u;
    default:
      return std::nullopt;
  }
}

// NVML and CUDA ordinals can differ, e.g. with CUDA_VISIBLE_DEVICES.
// Only use CUDA attributes from the matching physical PCI address.
void supplementFromCuda(NvidiaSpecs& specs) {
#ifdef AI_Z_ENABLE_CUDA
  const auto pci = bench::parsePciAddress(specs.pci);
  if (!pci) return;
  const auto* cu = dyn::cuda::api(nullptr);
  if (!cu || !cu->cuDeviceGetAttribute) return;
  const auto index = bench::matchGpu({GpuVendor::Nvidia, pci}, bench::cudaDevices(), false);
  dyn::cuda::CUdevice device{};
  if (index == bench::noGpu || cu->cuDeviceGet(&device, static_cast<int>(index)) != dyn::cuda::CUDA_SUCCESS) return;
  auto attribute = [&](int key) -> std::optional<unsigned> {
    int value = 0;
    if (cu->cuDeviceGetAttribute(&value, key, device) != dyn::cuda::CUDA_SUCCESS || value < 0)
      return std::nullopt;
    return static_cast<unsigned>(value);
  };
  // CUdevice_attribute values from the CUDA driver ABI.
  specs.sms = attribute(16).value_or(0);        // MULTIPROCESSOR_COUNT
  specs.l2Bytes = attribute(38).value_or(0);    // L2_CACHE_SIZE
  if (!specs.busBits) specs.busBits = attribute(37).value_or(0);  // GLOBAL_MEMORY_BUS_WIDTH
  if (!specs.major) {
    const auto major = attribute(75);   // COMPUTE_CAPABILITY_MAJOR
    const auto minor = attribute(76);   // COMPUTE_CAPABILITY_MINOR
    if (major && minor) {
      specs.major = *major;
      specs.minor = *minor;
    }
  }
#else
  (void)specs;
#endif
}

std::string_view architectureName(unsigned code) {
  // nvmlDeviceArchitecture_t
  switch (code) {
    case 2: return "Kepler";
    case 3: return "Maxwell";
    case 4: return "Pascal";
    case 5: return "Volta";
    case 6: return "Turing";
    case 7: return "Ampere";
    case 8: return "Ada Lovelace";
    case 9: return "Hopper";
    case 10: return "Blackwell";
    case 13: return "Rubin";
    default: return {};
  }
}

struct Board {
  std::string_view model;
  unsigned arch;
  std::string_view type;
};

// Desktop models only. Do not infer the memory type for cards with multiple
// variants. Source: https://www.nvidia.com/en-us/geforce/graphics-cards/compare/
const Board* desktopBoard(std::string_view name) {
  if (name.substr(0, 7) == "NVIDIA ") name.remove_prefix(7);
  constexpr std::string_view prefix = "GeForce RTX ";
  if (name.substr(0, prefix.size()) != prefix) return nullptr;
  name.remove_prefix(prefix.size());
  static constexpr Board boards[]{
      {"2060", 6, "GDDR6"}, {"2060 SUPER", 6, "GDDR6"}, {"2070", 6, "GDDR6"}, {"2070 SUPER", 6, "GDDR6"},
      {"2080", 6, "GDDR6"}, {"2080 SUPER", 6, "GDDR6"}, {"2080 Ti", 6, "GDDR6"},
      {"3050", 7, "GDDR6"}, {"3060", 7, "GDDR6"}, {"3060 Ti", 7, ""}, {"3070", 7, "GDDR6"},
      {"3070 Ti", 7, "GDDR6X"}, {"3080", 7, "GDDR6X"}, {"3080 Ti", 7, "GDDR6X"},
      {"3090", 7, "GDDR6X"}, {"3090 Ti", 7, "GDDR6X"},
      {"4060", 8, "GDDR6"}, {"4060 Ti", 8, "GDDR6"}, {"4070", 8, ""}, {"4070 SUPER", 8, "GDDR6X"},
      {"4070 Ti", 8, "GDDR6X"}, {"4070 Ti SUPER", 8, "GDDR6X"}, {"4080", 8, "GDDR6X"},
      {"4080 SUPER", 8, "GDDR6X"}, {"4090", 8, "GDDR6X"},
      {"5050", 10, "GDDR6"}, {"5060", 10, "GDDR7"}, {"5060 Ti", 10, "GDDR7"},
      {"5070", 10, "GDDR7"}, {"5070 Ti", 10, "GDDR7"}, {"5080", 10, "GDDR7"}, {"5090", 10, "GDDR7"}};
  for (const auto& board : boards) if (board.model == name) return &board;
  return nullptr;
}

// Matrix inputs, not shader instructions or benchmark implementations.
// https://docs.nvidia.com/cuda/cuda-programming-guide/05-appendices/compute-capabilities.html
std::string_view tensorInputs(unsigned major, unsigned minor, bool rtx) {
  // Some Turing GPUs (notably GTX 16) have no Tensor Cores.
  if (major == 7 && minor == 5 && rtx) return "FP16 INT8 INT4";
  if (major == 8) {
    if (minor == 0) return "FP64 TF32 FP16 BF16 INT8 INT4";
    if (minor == 6 || minor == 7) return "TF32 FP16 BF16 INT8 INT4";
    if (minor == 9) return "TF32 FP16 BF16 FP8 INT8 INT4";
  }
  if (major == 9 && minor == 0) return "FP64 TF32 FP16 BF16 FP8 INT8";
  if (major == 10 && minor == 0) return "FP64 TF32 FP16 BF16 FP8 FP6 FP4 INT8";
  if (major == 10 && minor == 7) return "FP64 TF32 FP16 BF16 FP8 FP6 FP4";
  if ((major == 10 && minor == 3) || (major == 11 && minor == 0) || major == 12)
    return "TF32 FP16 BF16 FP8 FP6 FP4 INT8";
  return {};
}

std::string decimal(double value) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(1) << value;
  return out.str();
}

std::string sizeText(std::uint64_t bytes, unsigned shift) {
  const auto unit = std::uint64_t{1} << shift;
  auto value = decimal(static_cast<double>(bytes) / unit);
  if (value.substr(value.size() - 2) == ".0") value.resize(value.size() - 2);
  return value;
}

std::string watts(unsigned mw) {
  if (mw % 1000 == 0) return std::to_string(mw / 1000);
  return decimal(mw / 1000.0);
}

}  // namespace

void appendNvidiaSpecs(std::vector<std::string>& lines, unsigned index, const NvidiaSpecs& s) {
  const auto* board = desktopBoard(s.name);
  if (board && s.architecture && s.architecture != board->arch) board = nullptr;
  const auto arch = board ? board->arch : s.architecture;
  lines.push_back("GPU" + std::to_string(index) + ": " + (s.name[0] ? s.name : "--"));
  auto add = [&](const std::string& key, std::string_view value) {
    if (!value.empty()) lines.push_back(" " + key + ": " + std::string(value));
  };
  if (s.memoryBytes) {
    auto memory = sizeText(s.memoryBytes, 30) + " GiB";
    if (board && !board->type.empty()) memory += " " + std::string(board->type);
    add("Memory", memory);
  }
  add("Architecture", architectureName(arch));
  unsigned cores = s.cores;
  if (!cores && s.sms) cores = s.sms * cudaCoresPerSm(s.major, s.minor).value_or(0);
  if (cores) add("CUDA Cores", std::to_string(cores));
  if (s.busBits) add("Memory bus", std::to_string(s.busBits) + "-bit");
  if (s.l2Bytes) add("L2 cache", sizeText(s.l2Bytes, 20) + " MiB");
  if (s.graphicsMaxMHz) add("Max Graphics Clock", std::to_string(s.graphicsMaxMHz) + " MHz");
  if (s.memoryMaxMHz) add("Max Memory Clock", std::to_string(s.memoryMaxMHz) + " MHz");
  if (s.transferMaxMTs) add("Max Memory Transfer Rate", std::to_string(s.transferMaxMTs) + " MT/s");
  // Use the driver-reported maximum transfer rate first. An instantaneous
  // memory clock must never change the displayed peak bandwidth.
  const double rate = s.transferMaxMTs ? s.transferMaxMTs : 2.0 * s.memoryMaxMHz;
  if (rate > 0) {
    add(s.transferMaxMTs ? "Max Memory Data Rate" : "Max Memory Data Rate (est.)", decimal(rate / 1000) + " Gb/s");
    if (s.busBits) add("Max Memory Bandwidth (est.)", decimal(rate * s.busBits / 8000) + " GB/s");
  }
  if (s.powerLimitMw) add("Power limit", watts(s.powerLimitMw) + " W");
  if (s.minPowerMw && s.maxPowerMw >= s.minPowerMw)
    add("Power range", watts(s.minPowerMw) + "-" + watts(s.maxPowerMw) + " W");
  else if (s.maxPowerMw) add("Max Power Limit", watts(s.maxPowerMw) + " W");
  if (s.linkGen && s.linkWidth) add("PCIe", std::to_string(s.linkWidth) + "x@" + std::to_string(s.linkGen) + ".0");
  if (s.maxLinkGen && s.maxLinkWidth)
    add("PCIe max", std::to_string(s.maxLinkWidth) + "x@" + std::to_string(s.maxLinkGen) + ".0");
  add("PCI address", s.pci);
  add("VBIOS", s.vbios);
  if (s.major) add("SM", std::to_string(s.major) + "." + std::to_string(s.minor));
  if (s.sms) add("SM count", std::to_string(s.sms));
  if (board) {
    const unsigned rt = arch == 10 ? 4 : arch - 5;
    add("Tensor cores", "Gen " + std::to_string(rt + 1));
    add("RT cores", "Gen " + std::to_string(rt));
    add("AV1", arch >= 8 ? "Encode + decode" : arch == 7 ? "Decode only" : "Unsupported");
  }
  add("Native tensor inputs", tensorInputs(s.major, s.minor, board != nullptr));
}

std::vector<std::string> probeNvidiaGpus(unsigned count) {
  std::vector<std::string> lines;
  for (unsigned i = 0; i < count; ++i) {
    auto specs = readNvmlSpecs(i);
    if (specs) {
      supplementFromCuda(*specs);
      appendNvidiaSpecs(lines, i, *specs);
    } else {
      lines.push_back("GPU" + std::to_string(i) + ": " + readNvmlGpuNameForGpu(i).value_or("--"));
    }
  }
  return lines;
}

}  // namespace aiz::hw
