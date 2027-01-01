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
    category: str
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


def _filters(
    device: Optional[str], gpu: Optional[int], backend: Optional[str], metrics: Optional[Sequence[str]],
    category: str,
) -> tuple[str, Optional[int], str, Optional[list[str]], str]:
    if not isinstance(category, str) or not category:
        raise ValueError("category must be a benchmark category name")
    if device is not None and (not isinstance(device, str) or not device):
        raise ValueError("device must be 'cpu' or 'gpu'")
    if gpu is not None and (type(gpu) is not int or not 0 <= gpu <= 0xFFFFFFFF):
        raise ValueError("gpu must be a non-negative 32-bit integer")
    if backend is not None and (not isinstance(backend, str) or not backend):
        raise ValueError("backend must be a backend name")
    if metrics is not None:
        if isinstance(metrics, str) or not isinstance(metrics, Sequence):
            raise ValueError("metrics must be a non-empty sequence of metric names")
        if any(not isinstance(key, str) for key in metrics):
            raise ValueError("each metric must be a string")
    return device or "", gpu, backend or "", list(metrics) if metrics is not None else None, category


def list_benchmarks(
    *,
    device: Optional[str] = None,
    gpu: Optional[int] = None,
    backend: Optional[str] = None,
    metrics: Optional[Sequence[str]] = None,
    category: str = "basic",
) -> list[BenchmarkInfo]:
    """Check benchmark availability without running workloads.

    Choose basic, inference, memory, projections, streaming, attention or blocks.
    Accepts the same filters as benchmark(). Unavailable entries include a reason
    in error. A valid selection with no matching catalog entries returns [].
    """
    return _benchmarks(*_filters(device, gpu, backend, metrics, category), False, None, None)


def benchmark(
    *,
    device: Optional[str] = None,
    gpu: Optional[int] = None,
    backend: Optional[str] = None,
    metrics: Optional[Sequence[str]] = None,
    category: str = "basic",
    progress: Optional[Callable[[int, int, str, str, str], None]] = None,
    report_path: Optional[Union[str, os.PathLike[str]]] = None,
) -> list[BenchmarkResult]:
    """Run selected benchmarks sequentially and return JSON-compatible records.

    Run one category (default basic). Select device='cpu' or 'gpu', a zero-based
    GPU index, a backend or metric names from list_benchmarks(). Names ignore case.
    Unavailable and failed entries have success=False and an error message.

    Before each check, call progress(current, total, device, metric, backend) if
    supplied. Counts start at 1 and include unavailable entries. Raising stops
    the run. Set report_path to create a new HTML file from the same results.
    """
    filters = _filters(device, gpu, backend, metrics, category)
    if progress is not None and not callable(progress):
        raise TypeError("progress must be callable")
    path = Path(report_path) if report_path is not None else None
    return _benchmarks(*filters, True, progress, path)
