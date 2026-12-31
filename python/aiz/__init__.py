"""
AI-Z Hardware Metrics Library

Provides Linux hardware telemetry and CPU and GPU benchmarks.
"""

from __future__ import annotations

import math
import time
from typing import Any, Iterator, Optional, TypedDict, Union

# Import the native extension module
from ._aiz_core import (
    # Structs
    Sample,
    RamUsage,
    NvmlTelemetry,
    LinuxGpuTelemetry,
    LinuxGpuDevice,
    GpuTelemetry,
    GpuVendor,
    HardwareInfo,
    GpuSampler,
    InferenceSampler,
    InferenceTelemetry,
    ProcessSampler,
    ProcessInfo,
    ProcessGpuUsage,
    # CPU functions
    sample_cpu,
    sample_cpu_max_core,
    sample_cpu_cores,
    sample_cpu_temperatures,
    # RAM functions
    sample_ram,
    _sample_io,
    # Disk functions
    sample_disk_read,
    sample_disk_write,
    # Network functions
    sample_network_rx,
    sample_network_tx,
    # GPU functions
    gpu_count,
    enumerate_gpus,
    sample_gpu,
    sample_all_gpus,
    # NVML-specific
    nvml_gpu_count,
    nvml_read_telemetry,
    nvml_read_gpu_name,
    # ROCm-specific
    rocm_gpu_count,
    # Hardware info
    probe_hardware,
)
from ._benchmarks import BenchmarkInfo, BenchmarkResult, benchmark, list_benchmarks

__version__ = "0.5.1"

__all__ = [
    # Version
    "__version__",
    "BenchmarkInfo",
    "BenchmarkResult",
    "benchmark",
    "list_benchmarks",
    "Metrics",
    "MetricsSample",
    "snapshot",
    "to_dict",
    "dmon",
    "GpuSampler",
    "InferenceSampler",
    "InferenceTelemetry",
    "ProcessSampler",
    "ProcessInfo",
    "ProcessGpuUsage",
    # Structs
    "Sample",
    "RamUsage",
    "NvmlTelemetry",
    "LinuxGpuTelemetry",
    "LinuxGpuDevice",
    "GpuTelemetry",
    "GpuVendor",
    "HardwareInfo",
    # CPU
    "sample_cpu",
    "sample_cpu_max_core",
    "sample_cpu_cores",
    "sample_cpu_temperatures",
    # RAM
    "sample_ram",
    # Disk
    "sample_disk_read",
    "sample_disk_write",
    # Network
    "sample_network_rx",
    "sample_network_tx",
    # GPU
    "gpu_count",
    "enumerate_gpus",
    "sample_gpu",
    "sample_all_gpus",
    # NVML
    "nvml_gpu_count",
    "nvml_read_telemetry",
    "nvml_read_gpu_name",
    # ROCm
    "rocm_gpu_count",
    # Hardware
    "probe_hardware",
]


class MetricsSample(TypedDict):
    cpu_pct: Optional[float]
    cpu_max_core_pct: Optional[float]
    ram: Optional[RamUsage]
    gpus: list[GpuTelemetry]
    disk_read_mbps: Optional[float]
    disk_write_mbps: Optional[float]
    network_rx_mbps: Optional[float]
    network_tx_mbps: Optional[float]


class Metrics:
    """Sample all metrics together. Pass a GpuSampler to retain GPU baselines."""

    def __init__(self, *, gpu_sampler: Optional[GpuSampler] = None) -> None:
        self._gpu_sampler = gpu_sampler

    def prime(self) -> None:
        """Initialize rate collectors. Wait one interval before sampling again."""
        sample_cpu()
        sample_cpu_max_core()
        _sample_io()
        if self._gpu_sampler is not None:
            self._gpu_sampler.sample()

    def sample(self) -> MetricsSample:
        """Read the metrics on this thread, preserving native RAM and GPU objects."""
        read, write, rx, tx = _sample_io()
        return {
            "cpu_pct": sample_cpu(),
            "cpu_max_core_pct": sample_cpu_max_core(),
            "ram": sample_ram(),
            "gpus": sample_all_gpus() if self._gpu_sampler is None else self._gpu_sampler.sample(),
            "disk_read_mbps": read,
            "disk_write_mbps": write,
            "network_rx_mbps": rx,
            "network_tx_mbps": tx,
        }


# Include inherited sensor properties without maintaining a second field list.
_RECORD_FIELDS = {
    cls: tuple(
        name
        for base in cls.__mro__
        for name, attr in vars(base).items()
        if isinstance(attr, property) and not name.startswith("_")
    )
    for cls in (
        Sample, RamUsage, GpuTelemetry, NvmlTelemetry, LinuxGpuTelemetry,
        LinuxGpuDevice, HardwareInfo, ProcessInfo, ProcessGpuUsage, InferenceTelemetry,
    )
}


def _plain(value: Any) -> Any:
    if value is None or isinstance(value, (str, int)):
        return value
    if isinstance(value, float):
        return value if math.isfinite(value) else None
    if isinstance(value, GpuVendor):
        return value.name
    if isinstance(value, (tuple, list)):
        return [_plain(item) for item in value]
    if isinstance(value, dict):
        return {key: _plain(item) for key, item in value.items()}
    for base in type(value).__mro__:
        if base in _RECORD_FIELDS:
            return {key: _plain(getattr(value, key)) for key in _RECORD_FIELDS[base]}
    raise TypeError(f"cannot convert {type(value).__name__} to JSON")


def to_dict(value: Union[
    MetricsSample, Sample, RamUsage, GpuTelemetry, NvmlTelemetry, LinuxGpuTelemetry,
    LinuxGpuDevice, HardwareInfo, ProcessInfo, ProcessGpuUsage, InferenceTelemetry,
]) -> dict[str, Any]:
    """Convert an existing sample or record to JSON-compatible data without polling."""
    result = _plain(value)
    if not isinstance(result, dict):
        raise TypeError("expected an AI-Z record or metrics sample")
    return result


def snapshot() -> dict[str, Any]:
    """Take one JSON-compatible Metrics sample using the current thread's baselines."""
    return to_dict(Metrics().sample())


def dmon(interval: float = 1.0, count: Optional[int] = None) -> Iterator[list[GpuTelemetry]]:
    """Yield GPU samples immediately and then every interval seconds, indefinitely by default."""
    if isinstance(interval, bool) or not math.isfinite(interval) or interval <= 0:
        raise ValueError("interval must be a finite positive number of seconds")
    if count is not None and (type(count) is not int or count <= 0):
        raise ValueError("count must be a positive integer or None")

    sampler = GpuSampler()
    deadline = time.monotonic()
    while True:
        yield sampler.sample()
        if count is not None:
            count -= 1
            if count == 0:
                return
        # Include both the native poll and the caller's work in the interval.
        now = time.monotonic()
        deadline = max(deadline + interval, now)
        if deadline > now:
            time.sleep(deadline - now)
