"""Exercise the installed benchmark API without requiring GPU workloads."""

import json
import os
import subprocess
import sys

import pytest

import aiz


def test_catalog_and_filters():
    entries = aiz.list_benchmarks(device="CPU")
    assert {row["metric"] for row in entries} >= {"matmul", "memory"}
    assert entries == aiz.list_benchmarks(device="cpu", category="BASIC")
    assert all(row["category"] == "basic" for row in entries)
    assert all(row["device"] == row["backend"] == "CPU" for row in entries)
    assert all("value" not in row and "success" not in row for row in entries)
    json.dumps(entries, allow_nan=False)

    memory, = aiz.list_benchmarks(backend="cpu", metrics=["MEMORY", "memory"])
    assert memory in entries
    assert memory["available"] and memory["error"] is None
    assert memory["unit"] == "GB/s"
    assert aiz.list_benchmarks(device="cpu", metrics=["fp32"]) == []
    assert aiz.benchmark(device="cpu", backend="cuda") == []


def test_cpu_benchmark_progress_and_filtered_report(tmp_path):
    events = []
    path = tmp_path / "memory.html"
    result, = aiz.benchmark(
        device="cpu", metrics=["memory"], progress=lambda *args: events.append(args),
        report_path=path,
    )
    assert events == [(1, 1, "CPU", "memory", "CPU")]
    assert result["available"] and result["success"]
    assert result["error"] is None
    assert result["value"] > 0 and result["unit"] == "GB/s"
    assert result["tx_gbps"] is None and not result["emulated"]
    json.dumps(result, allow_nan=False)
    html = path.read_text(encoding="utf-8")
    assert "CPU memory copy" in html and result["summary"] in html
    assert "MatMul" not in html
    with pytest.raises(FileExistsError):
        aiz.benchmark(device="cpu", report_path=str(path))
    assert path.read_text(encoding="utf-8") == html


def test_unavailable_runtime_does_not_stop_the_queue():
    # Load a known library without an ORT entry point in a fresh process.
    # The core caches the runtime (including failures) on first use.
    code = """
import aiz, json
events = []
results = aiz.benchmark(device="cpu", progress=lambda *args: events.append(args))
print(json.dumps([results, events], allow_nan=False))
"""
    env = dict(os.environ, AI_Z_ONNXRUNTIME_PATH=aiz._aiz_core.__file__)
    output = subprocess.check_output([sys.executable, "-c", code], text=True, env=env)
    results, events = json.loads(output)
    assert events == [[i, len(results), row["device"], row["metric"], row["backend"]]
                      for i, row in enumerate(results, 1)]
    rows = {row["metric"]: row for row in results}
    matmul = rows["matmul"]
    assert not matmul["available"] and not matmul["success"]
    assert matmul["error"] and matmul["value"] is None
    assert rows["memory"]["success"]


def test_progress_can_cancel_before_first_workload(tmp_path):
    path = tmp_path / "cancelled.html"

    def cancel(*args):
        raise RuntimeError("stop now")

    with pytest.raises(RuntimeError, match="stop now"):
        aiz.benchmark(device="cpu", progress=cancel, report_path=path)
    assert not path.exists()
    with pytest.raises(TypeError, match="progress"):
        aiz.benchmark(device="cpu", progress=True)


@pytest.mark.parametrize("filters", [
    {"device": "tpu"}, {"device": "cpu", "gpu": 0},
    {"gpu": -1}, {"gpu": True}, {"gpu": 0.5}, {"gpu": 2**32},
    {"category": "unknown"}, {"category": ""}, {"category": 1},
    {"backend": "bad"}, {"metrics": "memory"}, {"metrics": []},
    {"metrics": ["memory", "bad"]}, {"metrics": [1]},
])
def test_bad_filters_are_rejected_before_execution(filters):
    with pytest.raises(ValueError):
        aiz.list_benchmarks(**filters)
    with pytest.raises(ValueError):
        aiz.benchmark(**filters, progress=lambda *args: pytest.fail("unexpected run"))


def test_gpu_filter_and_hip_alias():
    entries = aiz.list_benchmarks(device="gpu", metrics=["fp32"])
    assert all(row["category"] == "basic" for row in entries)
    assert all(row["device"].startswith("GPU ") and row["metric"] == "fp32" for row in entries)
    expected = [row for row in entries if row["backend"] == "ROCm" and row["device"] == "GPU 0"]
    assert aiz.list_benchmarks(gpu=0, backend="hip", metrics=["fp32"]) == expected


def test_category_selection_and_report(tmp_path):
    entries = aiz.list_benchmarks(device="cpu", category="INFERENCE")
    assert {row["metric"] for row in entries} == {
        "decode_projection", "prefill_projection", "decode_100", "prefill_100",
    }
    assert all(row["category"] == "inference" for row in entries)
    assert aiz.list_benchmarks(device="cpu", metrics=["decode_projection"]) == []
    assert aiz.benchmark(device="cpu", category="memory", metrics=["memory"]) == []
    path = tmp_path / "memory-scaling.html"
    events = []
    result, = aiz.benchmark(
        category="MEMORY", backend="CPU", metrics=["COPY_32KIB", "copy_32kib"],
        progress=lambda *args: events.append(args), report_path=path,
    )
    assert events == [(1, 1, "CPU", "copy_32kib", "CPU")]
    assert result["category"] == "memory" and result["metric"] == "copy_32kib"
    assert result["success"] and result["value"] > 0 and result["unit"] == "GB/s"
    html = path.read_text(encoding="utf-8")
    assert 'data-category="memory"' in html and 'data-category="basic"' not in html
    json.dumps(result, allow_nan=False)


@pytest.mark.parametrize("category,metric,count", [
    ("projections", "ffn_up_q4_k", 16),
    ("streaming", "decode_pinned", 8),
    ("attention", "gqa_4k_host", 11),
    ("blocks", "block_2k_stream_ffn", 6),
])
def test_gpu_categories(category, metric, count):
    assert aiz.list_benchmarks(category=category, device="cpu") == []
    entries = aiz.list_benchmarks(category=category, backend="OpenCL")
    assert all(row["category"] == category and row["device"].startswith("GPU ") for row in entries)
    for device in {row["device"] for row in entries}:
        names = {row["metric"] for row in entries if row["device"] == device}
        assert len(names) == count and metric in names
    selected = aiz.list_benchmarks(category=category, backend="opencl", metrics=[metric.upper()])
    assert selected == [row for row in entries if row["metric"] == metric]
