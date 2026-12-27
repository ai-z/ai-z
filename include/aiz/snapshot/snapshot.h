// SPDX-License-Identifier: MIT
// Snapshot - JSON-serializable system telemetry snapshots

#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace aiz {

/// Represents a single device's telemetry snapshot.
/// All values are pre-formatted strings for JSON output.
struct DeviceSnapshot {
  std::string device_type;     // "gpu", "cpu", "npu", "disk", "network", "ram"
  std::string device_name;

  // GPU-specific
  std::optional<std::string> gpu_clock;
  std::optional<std::string> mem_clock;
  std::optional<std::string> temp;
  std::optional<std::string> fan_speed;
  std::optional<std::string> power_draw;
  std::optional<std::string> gpu_util;
  std::optional<std::string> mem_util;
  std::optional<std::string> vram_used;
  std::optional<std::string> vram_total;

  std::optional<std::string> pci_slot;
  std::optional<std::string> source;
  std::optional<std::string> vram_util;
  std::optional<std::string> memory_activity;
  std::optional<std::string> hotspot_temp;
  std::optional<std::string> memory_temp;
  std::optional<std::string> fan_rpm;
  std::optional<std::string> power_limit;
  std::optional<std::string> voltage;
  std::optional<std::string> throttled;
  std::optional<std::string> video_activity;
  std::optional<std::string> compute_util;
  std::optional<std::string> render_util;
  std::optional<std::string> client_busy;
  std::optional<std::string> copy_util;
  std::optional<std::string> media_enhancement_util;
  std::optional<std::string> three_d_util;
  std::optional<std::string> eu_active;
  std::optional<std::string> eu_stall;
  std::optional<std::string> eu_idle;
  std::optional<std::string> memory_read;
  std::optional<std::string> memory_write;
  std::optional<std::string> memory_bandwidth_util;
  std::optional<std::string> xe_link_rx;
  std::optional<std::string> xe_link_tx;
  std::optional<std::string> package_power;
  std::optional<std::string> package_energy;
  std::optional<std::string> power_burst;
  std::optional<std::string> power_peak;
  std::optional<std::string> power_max_limit;
  std::optional<std::string> vram_free;
  std::optional<std::string> board_temp;
  std::optional<std::string> regulator_temp;
  std::optional<std::string> offline_memory_pages;
  std::optional<std::string> ecc_enabled;
  std::optional<std::string> device_health;
  std::optional<std::string> throttle_reason;
  // Per-engine, fabric-port and RAS fields have device-dependent names.
  std::vector<std::pair<std::string, std::string>> gpu_counters;
  std::optional<std::string> encoder_util;
  std::optional<std::string> decoder_util;
  std::optional<std::string> soc_clock;
  std::optional<std::string> fabric_clock;
  std::optional<std::string> dclk;
  std::optional<std::string> soc_voltage;
  std::optional<std::string> mem_voltage;
  std::optional<std::string> vr_gfx_temp;
  std::optional<std::string> vr_soc_temp;
  std::optional<std::string> vr_mem_temp;
  std::optional<std::string> visible_vram_used;
  std::optional<std::string> visible_vram_total;
  std::optional<std::string> sample_cycles;
  std::optional<std::string> prochot_cycles;
  std::optional<std::string> ppt_cycles;
  std::optional<std::string> socket_thermal_cycles;
  std::optional<std::string> vr_thermal_cycles;
  std::optional<std::string> hbm_thermal_cycles;
  std::optional<std::string> gtt_used;
  std::optional<std::string> gtt_total;
  std::optional<std::string> ecc_correctable;
  std::optional<std::string> ecc_uncorrectable;
  std::optional<std::string> ecc_deferred;
  std::optional<std::string> pcie_gen;
  std::optional<std::string> pcie_width;
  std::optional<std::string> pcie_capacity;
  std::optional<std::string> pcie_rx;
  std::optional<std::string> pcie_tx;
  std::optional<std::string> pcie_total;
  std::optional<std::string> pcie_status;
  std::optional<std::string> pstate;
  std::optional<std::string> jpeg_util;
  std::optional<std::string> ofa_util;
  std::optional<std::string> video_clock;
  std::optional<std::string> power_average;
  std::optional<std::string> power_instant;
  std::optional<std::string> energy;
  std::optional<std::string> power_cap_time;
  std::optional<std::string> thermal_throttle_time;
  std::optional<std::string> sw_thermal_slowdown_time;
  std::optional<std::string> hw_thermal_slowdown_time;
  std::optional<std::string> hw_power_brake_time;
  std::optional<std::string> pcie_replay_count;
  std::optional<std::string> bar1_used;
  std::optional<std::string> bar1_total;

  // CPU-specific
  std::optional<std::string> cpu_util;
  std::optional<std::string> core_count;

  // NPU-specific
  std::optional<std::string> npu_vendor;
  std::optional<std::string> peak_tops;
  std::optional<std::string> driver_version;

  // Disk-specific
  std::optional<std::string> read_bw;
  std::optional<std::string> write_bw;
  std::optional<std::string> total_bw;

  // Network-specific
  std::optional<std::string> rx_bw;
  std::optional<std::string> tx_bw;

  // RAM-specific
  std::optional<std::string> ram_used;
  std::optional<std::string> ram_total;
  std::optional<std::string> ram_util;
};

/// Represents a complete system snapshot with timestamp.
struct SystemSnapshot {
  std::string timestamp;
  std::vector<DeviceSnapshot> devices;
};

/// Capture a snapshot of all detected devices.
/// This aggregates GPU, CPU, NPU, RAM, Disk, and Network telemetry.
SystemSnapshot captureSystemSnapshot();

/// Convert a snapshot to JSON string.
std::string snapshotToJson(const SystemSnapshot& snapshot);

/// Run snapshot loop, clearing screen and outputting JSON at the given interval.
/// Returns 0 on clean exit (Ctrl+C), non-zero on error.
int runSnapshotLoop(int intervalMs);

/// Clear the terminal screen (platform-specific).
void clearScreen();

}  // namespace aiz
