#include <aiz/metrics/intel_level_zero.h>

#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN)

#include <aiz/platform/dynlib.h>

#include <level_zero/zes_api.h>

#include <cstdint>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace aiz {
namespace {

struct SysmanApi {
  decltype(&zesInit) init = nullptr;
  decltype(&zesDriverGet) driverGet = nullptr;
  decltype(&zesDeviceGet) deviceGet = nullptr;
  decltype(&zesDevicePciGetProperties) devicePciGetProperties = nullptr;
  decltype(&zesDeviceEnumMemoryModules) deviceEnumMemoryModules = nullptr;
  decltype(&zesMemoryGetProperties) memoryGetProperties = nullptr;
  decltype(&zesMemoryGetState) memoryGetState = nullptr;
};

struct SysmanDevice {
  std::string pciSlotName;
  std::vector<zes_mem_handle_t> memoryModules;
};

struct SysmanState {
  std::unique_ptr<platform::DynamicLibrary> library;
  SysmanApi api;
  std::vector<SysmanDevice> devices;
  bool available = false;
};

std::string formatPciAddress(const zes_pci_address_t& address) {
  std::ostringstream output;
  output << std::hex << std::setfill('0')
         << std::setw(4) << address.domain << ':'
         << std::setw(2) << address.bus << ':'
         << std::setw(2) << address.device << '.'
         << address.function;
  return output.str();
}

template <typename Function>
bool loadSymbol(platform::DynamicLibrary& library, const char* name, Function& function) {
  return library.loadSymbol(name, function);
}

void initialize(SysmanState& state) {
  std::string error;
  state.library = platform::loadLibrary({"libze_loader.so.1", "libze_loader.so"}, &error);
  if (!state.library || !state.library->isValid()) return;

  if (!loadSymbol(*state.library, "zesInit", state.api.init) ||
      !loadSymbol(*state.library, "zesDriverGet", state.api.driverGet) ||
      !loadSymbol(*state.library, "zesDeviceGet", state.api.deviceGet) ||
      !loadSymbol(*state.library, "zesDevicePciGetProperties", state.api.devicePciGetProperties) ||
      !loadSymbol(*state.library, "zesDeviceEnumMemoryModules", state.api.deviceEnumMemoryModules) ||
      !loadSymbol(*state.library, "zesMemoryGetProperties", state.api.memoryGetProperties) ||
      !loadSymbol(*state.library, "zesMemoryGetState", state.api.memoryGetState)) {
    return;
  }

  if (state.api.init(0) != ZE_RESULT_SUCCESS) return;

  std::uint32_t driverCount = 0;
  if (state.api.driverGet(&driverCount, nullptr) != ZE_RESULT_SUCCESS || driverCount == 0) return;
  std::vector<zes_driver_handle_t> drivers(driverCount);
  if (state.api.driverGet(&driverCount, drivers.data()) != ZE_RESULT_SUCCESS) return;

  for (const auto driver : drivers) {
    std::uint32_t deviceCount = 0;
    if (state.api.deviceGet(driver, &deviceCount, nullptr) != ZE_RESULT_SUCCESS || deviceCount == 0) continue;
    std::vector<zes_device_handle_t> devices(deviceCount);
    if (state.api.deviceGet(driver, &deviceCount, devices.data()) != ZE_RESULT_SUCCESS) continue;

    for (const auto device : devices) {
      zes_pci_properties_t pci{};
      pci.stype = ZES_STRUCTURE_TYPE_PCI_PROPERTIES;
      if (state.api.devicePciGetProperties(device, &pci) != ZE_RESULT_SUCCESS) continue;

      std::uint32_t memoryCount = 0;
      if (state.api.deviceEnumMemoryModules(device, &memoryCount, nullptr) != ZE_RESULT_SUCCESS || memoryCount == 0) {
        continue;
      }
      std::vector<zes_mem_handle_t> memoryModules(memoryCount);
      if (state.api.deviceEnumMemoryModules(device, &memoryCount, memoryModules.data()) != ZE_RESULT_SUCCESS) continue;
      memoryModules.resize(memoryCount);

      state.devices.push_back(SysmanDevice{formatPciAddress(pci.address), std::move(memoryModules)});
    }
  }

  state.available = !state.devices.empty();
}

SysmanState& sysmanState() {
  static SysmanState state;
  static std::once_flag initialized;
  std::call_once(initialized, [&]() { initialize(state); });
  return state;
}

}  // namespace

std::optional<IntelLevelZeroMemory> readIntelLevelZeroMemoryForPci(const std::string& pciSlotName) {
  auto& state = sysmanState();
  if (!state.available) return std::nullopt;

  for (const auto& device : state.devices) {
    if (device.pciSlotName != pciSlotName) continue;

    std::uint64_t usedBytes = 0;
    std::uint64_t totalBytes = 0;
    for (const auto memory : device.memoryModules) {
      zes_mem_properties_t properties{};
      properties.stype = ZES_STRUCTURE_TYPE_MEM_PROPERTIES;
      if (state.api.memoryGetProperties(memory, &properties) != ZE_RESULT_SUCCESS ||
          properties.location != ZES_MEM_LOC_DEVICE) {
        continue;
      }

      zes_mem_state_t memoryState{};
      memoryState.stype = ZES_STRUCTURE_TYPE_MEM_STATE;
      if (state.api.memoryGetState(memory, &memoryState) != ZE_RESULT_SUCCESS) continue;

      const std::uint64_t moduleTotal = properties.physicalSize > 0 ? properties.physicalSize : memoryState.size;
      if (moduleTotal == 0) continue;
      totalBytes += moduleTotal;
      if (moduleTotal >= memoryState.free) usedBytes += moduleTotal - memoryState.free;
    }

    if (totalBytes == 0) return std::nullopt;
    constexpr double bytesPerGiB = 1024.0 * 1024.0 * 1024.0;
    return IntelLevelZeroMemory{
        static_cast<double>(usedBytes) / bytesPerGiB,
        static_cast<double>(totalBytes) / bytesPerGiB,
    };
  }

  return std::nullopt;
}

}  // namespace aiz

#else

namespace aiz {

std::optional<IntelLevelZeroMemory> readIntelLevelZeroMemoryForPci(const std::string&) {
  return std::nullopt;
}

}  // namespace aiz

#endif
