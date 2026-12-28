"""Discover and run the same CPU and GPU benchmarks as the AI-Z application."""

from __future__ import annotations

import os
from pathlib import Path
from typing import Callable, Optional, Sequence, TypedDict, Union

from ._aiz_core import _benchmarks


class BenchmarkInfo(TypedDict):
    """A device, backend and metric in the native benchmark catalog."""

    device: str
    name: str
    backend: str
    version: str
    metric: str
    unit: str
    available: bool
    error: Optional[str]


class BenchmarkResult(BenchmarkInfo):
    """A benchmark outcome. For PCIe, value is RX and tx_gbps is TX."""

    success: bool
    value: Optional[float]
    tx_gbps: Optional[float]
    emulated: bool
    workload: str
    summary: str


_BACKENDS = {name.lower(): name for name in ("CPU", "CUDA", "ROCm", "OpenCL", "Vulkan", "oneAPI")}
_BACKENDS["hip"] = "ROCm"


def _filters(
    device: Optional[str], gpu: Optional[int], backend: Optional[str], metrics: Optional[Sequence[str]],
) -> tuple[str, Optional[int], str, list[str]]:
    if device is not None and (not isinstance(device, str) or device.lower() not in ("gpu", "cpu")):
        raise ValueError("device must be 'cpu' or 'gpu'")
    kind = device.lower() if device else ""
    if gpu is not None:
        if type(gpu) is not int or not 0 <= gpu <= 0xFFFFFFFF:
            raise ValueError("gpu must be a non-negative 32-bit integer")
        if kind == "cpu":
            raise ValueError("gpu cannot be combined with device='cpu'")
        kind = "gpu"
    if backend is not None and (not isinstance(backend, str) or backend.lower() not in _BACKENDS):
        raise ValueError("backend must be one of " + ", ".join(_BACKENDS))
    keys = []
    if metrics is not None:
        if isinstance(metrics, str) or not isinstance(metrics, Sequence) or not metrics:
            raise ValueError("metrics must be a non-empty sequence of metric names")
        for key in metrics:
            if not isinstance(key, str):
                raise ValueError("each metric must be a string")
            keys.append(key.lower())
    return kind, gpu, _BACKENDS[backend.lower()] if backend else "", keys


def list_benchmarks(
    *,
    device: Optional[str] = None,
    gpu: Optional[int] = None,
    backend: Optional[str] = None,
    metrics: Optional[Sequence[str]] = None,
) -> list[BenchmarkInfo]:
    """Check benchmark availability without running workloads.

    Accepts the same filters as benchmark(). Unavailable entries include a reason
    in error. A valid selection with no matching catalog entries returns [].
    """
    entries, _ = _benchmarks(*_filters(device, gpu, backend, metrics), False, None, False)
    return entries


def benchmark(
    *,
    device: Optional[str] = None,
    gpu: Optional[int] = None,
    backend: Optional[str] = None,
    metrics: Optional[Sequence[str]] = None,
    progress: Optional[Callable[[int, int, str, str, str], None]] = None,
    report_path: Optional[Union[str, os.PathLike[str]]] = None,
) -> list[BenchmarkResult]:
    """Run selected benchmarks sequentially and return JSON-compatible records.

    With no filters, run the full suite. Select device='cpu' or 'gpu', a zero-based
    GPU index, a backend or metric names from list_benchmarks(). Names ignore case.
    Unavailable and failed entries have success=False and an error message.

    Before each check, call progress(current, total, device, metric, backend) if
    supplied. Counts start at 1 and include unavailable entries. Raising stops
    the run. Set report_path to create a new HTML file from the same results.
    """
    filters = _filters(device, gpu, backend, metrics)
    if progress is not None and not callable(progress):
        raise TypeError("progress must be callable")
    path = Path(report_path) if report_path is not None else None
    if path is not None and path.exists():
        raise FileExistsError(path)
    results, html = _benchmarks(*filters, True, progress, path is not None)
    if path is not None:
        with path.open("x", encoding="utf-8") as output:
            output.write(html)
    return results
