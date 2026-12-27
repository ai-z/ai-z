"""
Tests for AI-Z Python bindings.

These tests verify the Python API works correctly. They're designed to pass
on any Linux system, even without GPU hardware.
"""

from importlib import metadata
import time

import pytest


def test_import():
    """Test that the aiz module can be imported."""
    import aiz
    assert hasattr(aiz, '__version__')
    assert hasattr(aiz, 'sample_cpu')
    assert hasattr(aiz, 'sample_ram')
    assert hasattr(aiz, 'sample_gpu')


def test_version():
    """The installed distribution and the import must report the same release."""
    import aiz
    version = aiz.__version__
    assert version == metadata.version("ai-z")
    assert isinstance(version, str)
    # Should be semantic versioning
    parts = version.split('.')
    assert len(parts) >= 2


def test_sample_cpu():
    """Test CPU sampling returns valid data after priming."""
    import aiz
    
    # First call primes the collector
    result1 = aiz.sample_cpu()
    # First call may return None (needs baseline)
    
    time.sleep(0.1)
    
    # Second call should return a value
    result2 = aiz.sample_cpu()
    if result2 is not None:
        assert isinstance(result2, float)
        assert 0.0 <= result2 <= 100.0


def test_sample_cpu_max_core():
    """Test max-core CPU sampling."""
    import aiz
    
    # Prime
    aiz.sample_cpu_max_core()
    time.sleep(0.1)
    
    result = aiz.sample_cpu_max_core()
    if result is not None:
        assert isinstance(result, float)
        assert 0.0 <= result <= 100.0


def test_sample_ram():
    """Test RAM sampling returns valid data."""
    import aiz
    
    ram = aiz.sample_ram()
    assert ram is not None
    
    assert hasattr(ram, 'used_gib')
    assert hasattr(ram, 'total_gib')
    assert hasattr(ram, 'used_pct')
    
    assert isinstance(ram.used_gib, float)
    assert isinstance(ram.total_gib, float)
    assert isinstance(ram.used_pct, float)
    
    assert ram.total_gib > 0
    assert ram.used_gib >= 0
    assert ram.used_gib <= ram.total_gib
    assert 0.0 <= ram.used_pct <= 100.0


def test_sample_disk():
    """Test disk bandwidth sampling."""
    import aiz
    
    # Prime
    aiz.sample_disk_read()
    aiz.sample_disk_write()
    time.sleep(0.1)
    
    read = aiz.sample_disk_read()
    write = aiz.sample_disk_write()
    
    # Values may be None if no disk activity
    if read is not None:
        assert isinstance(read, float)
        assert read >= 0
    
    if write is not None:
        assert isinstance(write, float)
        assert write >= 0


def test_sample_network():
    """Test network bandwidth sampling."""
    import aiz
    
    # Prime
    aiz.sample_network_rx()
    aiz.sample_network_tx()
    time.sleep(0.1)
    
    rx = aiz.sample_network_rx()
    tx = aiz.sample_network_tx()
    
    if rx is not None:
        assert isinstance(rx, float)
        assert rx >= 0
    
    if tx is not None:
        assert isinstance(tx, float)
        assert tx >= 0


def test_gpu_count():
    """Test GPU count function."""
    import aiz
    
    count = aiz.gpu_count()
    assert isinstance(count, int)
    assert count >= 0


def test_sample_all_gpus():
    """Test sampling all GPUs returns a list."""
    import aiz
    
    gpus = aiz.sample_all_gpus()
    assert isinstance(gpus, list)
    
    for gpu in gpus:
        assert hasattr(gpu, 'index')
        assert hasattr(gpu, 'name')
        assert hasattr(gpu, 'vendor')
        assert hasattr(gpu, 'source')


def test_enumerate_gpus():
    """Test GPU enumeration."""
    import aiz
    
    gpus = aiz.enumerate_gpus()
    assert isinstance(gpus, list)
    
    for gpu in gpus:
        assert hasattr(gpu, 'index')
        assert hasattr(gpu, 'drm_card')
        assert hasattr(gpu, 'driver')
        assert hasattr(gpu, 'vendor')


def test_probe_hardware():
    """Test hardware probing returns valid info."""
    import aiz
    
    hw = aiz.probe_hardware()
    
    assert hasattr(hw, 'os_pretty')
    assert hasattr(hw, 'kernel_version')
    assert hasattr(hw, 'cpu_name')
    assert hasattr(hw, 'ram_summary')
    
    # These should be non-empty strings on any Linux system
    assert isinstance(hw.os_pretty, str)
    assert isinstance(hw.cpu_name, str)
    assert len(hw.cpu_name) > 0
    
    # to_lines should return a list of strings
    lines = hw.to_lines()
    assert isinstance(lines, list)
    assert isinstance(hw.per_gpu_lines, list)
    assert all(isinstance(line, str) and line in lines for line in hw.per_gpu_lines)


def test_gpu_vendor_enum():
    """Test GpuVendor enum values."""
    import aiz
    
    assert hasattr(aiz, 'GpuVendor')
    assert hasattr(aiz.GpuVendor, 'Unknown')
    assert hasattr(aiz.GpuVendor, 'Nvidia')
    assert hasattr(aiz.GpuVendor, 'Amd')
    assert hasattr(aiz.GpuVendor, 'Intel')


def test_metrics_class():
    """Test the convenience Metrics class."""
    import aiz
    
    m = aiz.Metrics()
    assert hasattr(m, 'prime')
    assert hasattr(m, 'sample')
    
    m.prime()
    time.sleep(0.2)
    
    snapshot = m.sample()
    assert isinstance(snapshot, dict)
    assert 'cpu_pct' in snapshot
    assert 'ram' in snapshot
    assert 'gpus' in snapshot
    assert 'disk_read_mbps' in snapshot
    assert 'network_rx_mbps' in snapshot


def test_nvml_functions():
    """Test NVML-specific functions don't crash (may return None)."""
    import aiz
    
    # These may return None if no NVIDIA GPU or NVML unavailable
    count = aiz.nvml_gpu_count()
    assert count is None or isinstance(count, int)
    
    if count and count > 0:
        telemetry = aiz.nvml_read_telemetry(0)
        name = aiz.nvml_read_gpu_name(0)
        # Just verify they don't crash


def test_rocm_functions():
    """Test ROCm-specific functions don't crash (may return None)."""
    import aiz
    
    count = aiz.rocm_gpu_count()
    assert count is None or isinstance(count, int)


def test_optional_device_counters():
    import aiz

    for sample in (aiz.GpuTelemetry(), aiz.NvmlTelemetry()):
        for key in ("jpeg_util_pct", "ofa_util_pct", "video_clock_mhz", "fan_pct",
                    "fan_rpm", "power_limit_watts", "power_average_watts",
                    "power_instant_watts", "energy_mj", "throttled", "power_cap_ns",
                    "thermal_throttle_ns", "sw_thermal_slowdown_ns",
                    "hw_thermal_slowdown_ns", "hw_power_brake_ns", "pcie_link_gen",
                    "pcie_link_width", "pcie_replay_count", "bar1_used_bytes", "bar1_total_bytes"):
            assert getattr(sample, key) is None


def test_gpu_sensor_fields():
    import aiz

    empty = aiz.GpuTelemetry()
    for key in ("gpu_clock_mhz", "mem_clock_mhz", "memory_activity_pct",
                "hotspot_c", "memory_temp_c", "power_limit_watts", "fan_rpm",
                "fan_pct", "voltage_mv", "throttled", "video_activity_pct",
                "soc_clock_mhz", "fabric_clock_mhz", "dclk_mhz", "soc_voltage_mv", "mem_voltage_mv",
                "vr_gfx_temp_c", "vr_soc_temp_c", "vr_mem_temp_c", "visible_vram_used_gib",
                "visible_vram_total_gib", "sample_cycles", "prochot_cycles", "ppt_cycles",
                "socket_thermal_cycles", "vr_thermal_cycles", "hbm_thermal_cycles",
                "client_busy_pct", "compute_util_pct", "render_util_pct", "copy_util_pct",
                "media_enhancement_util_pct", "three_d_util_pct", "eu_active_pct",
                "eu_stall_pct", "eu_idle_pct", "memory_read_mbps",
                "memory_write_mbps", "memory_bandwidth_pct", "xe_link_rx_mbps",
                "xe_link_tx_mbps", "package_power_watts", "package_energy_mj",
                "power_burst_watts", "power_peak_watts", "board_temp_c",
                "power_max_limit_watts", "vram_free_gib",
                "offline_memory_pages", "ecc_enabled", "device_health",
                "regulator_temp_c", "throttle_reason",
                "gtt_used_gib", "gtt_total_gib", "ecc_correctable",
                "ecc_uncorrectable", "ecc_deferred", "pcie_link_gen",
                "pcie_link_width", "pcie_capacity_gbps", "pcie_total_gbps",
                "pcie_rx_mbps", "pcie_tx_mbps"):
        assert getattr(empty, key) is None
    assert empty.engine_util_pct == {}
    assert empty.xe_link_mbps == {}
    assert empty.ras_errors == {}

    for index, gpu in enumerate(aiz.sample_all_gpus()):
        assert gpu.index == index
        assert gpu.name
        for value in (gpu.memory_activity_pct, gpu.fan_pct, gpu.video_activity_pct):
            assert value is None or 0 <= value <= 100
        if gpu.pcie_status == "No traffic counters":
            assert gpu.pcie_rx_mbps is None and gpu.pcie_total_gbps is None
        if gpu.throttled is not None:
            assert isinstance(gpu.throttled, bool)


if __name__ == "__main__":
    pytest.main([__file__, "-v"])
