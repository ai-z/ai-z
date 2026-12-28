#include <cstdint>

// Two adapters whose index order differs from the PCI order. Deliberately
// omit the optional power, temperature and performance-level symbols.
extern "C" {
int rsmi_init(std::uint64_t) { return 0; }
int rsmi_shut_down() { return 0; }
int rsmi_num_monitor_devices(std::uint32_t* count) { *count = 2; return 0; }
int rsmi_dev_pci_id_get(std::uint32_t index, std::uint64_t* id) {
  *id = index ? 0x0300 : 0x0400;
  return 0;
}
int rsmi_dev_busy_percent_get(std::uint32_t index, std::uint32_t* busy) {
  *busy = index ? 0 : 51;
  return 0;
}
int rsmi_dev_memory_usage_get(std::uint32_t index, int, std::uint64_t* used) {
  *used = index ? 2ULL << 30 : UINT64_MAX;
  return 0;
}
int rsmi_dev_memory_total_get(std::uint32_t, int, std::uint64_t* total) {
  *total = 8ULL << 30;
  return 0;
}
}
