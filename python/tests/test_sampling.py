"""Exercise the installed Python package with or without a visible GPU."""

from concurrent.futures import ThreadPoolExecutor
import fcntl
import json
import os
from pathlib import Path
import resource
import subprocess
import sys
import time

import pytest

import aiz


def test_snapshot_is_numeric_and_preserves_the_sample(monkeypatch):
    ram = aiz.RamUsage()
    ram.total_gib = 16
    gpu = aiz.GpuTelemetry()
    gpu.vendor = aiz.GpuVendor.Intel
    gpu.index = 3
    gpu.name = "GPU 3"
    monkeypatch.setattr(aiz, "sample_ram", lambda: ram)
    monkeypatch.setattr(aiz, "sample_all_gpus", lambda: [gpu])
    monkeypatch.setattr(aiz, "sample_cpu", lambda: 0.0)

    sample = aiz.Metrics().sample()
    assert sample["ram"] is ram
    assert sample["gpus"] == [gpu]
    exported = aiz.to_dict(sample)
    assert set(exported) == set(aiz.MetricsSample.__annotations__)
    assert exported["cpu_pct"] == 0.0
    assert exported["ram"] == {"used_gib": 0.0, "total_gib": 16.0, "used_pct": 0.0}
    device = exported["gpus"][0]
    assert device["vendor"] == "Intel"
    assert device["index"] == 3
    assert device["energy_mj"] is None
    assert device["pcie_load_estimated"] is False
    assert device["engine_util_pct"] == {}
    assert device["sm_active_pct"] is None
    assert set(device) == {key for key in dir(gpu) if not key.startswith("_")}
    assert json.loads(json.dumps(exported, allow_nan=False)) == exported

    gpu.name = "changed"
    assert device["name"] == "GPU 3"
    ram.used_pct = float("nan")
    assert aiz.snapshot()["ram"]["used_pct"] is None
    monkeypatch.setattr(aiz, "sample_ram", lambda: None)
    monkeypatch.setattr(aiz, "sample_all_gpus", lambda: [])
    assert aiz.snapshot()["ram"] is None
    assert aiz.snapshot()["gpus"] == []


def test_export_subclasses_uses_only_native_fields():
    class Ram(aiz.RamUsage):
        @property
        def extra(self):
            pytest.fail("unexpected access to a user property")

    ram = Ram()
    ram.total_gib = 32
    exported = aiz.to_dict(ram)
    assert exported == {"used_gib": 0.0, "total_gib": 32.0, "used_pct": 0.0}
    assert aiz.to_dict({"ram": ram}) == {"ram": exported}
    with pytest.raises(TypeError):
        aiz.to_dict({"ram": object()})


def test_gpu_probes_with_many_open_files():
    # A server can already have more than FD_SETSIZE sockets when it imports AI-Z.
    soft_limit, _ = resource.getrlimit(resource.RLIMIT_NOFILE)
    if soft_limit != resource.RLIM_INFINITY and soft_limit < 1100:
        pytest.skip("low file descriptor limit")
    subprocess.run([sys.executable, "-c", """
import os
import aiz
counts = (aiz.nvml_gpu_count(), aiz.rocm_gpu_count())
files = [os.open(os.devnull, os.O_RDONLY) for _ in range(1030)]
assert (aiz.nvml_gpu_count(), aiz.rocm_gpu_count()) == counts
"""], check=True, timeout=15)


def test_probe_closes_unrelated_inheritable_files(tmp_path, monkeypatch):
    # Exercise the installed wheel's spawn code even on a machine without GPUs.
    # A retained pipe writer would prevent a server's readers from seeing EOF.
    probe = tmp_path / "probe"
    with open(os.devnull, "rb") as source:
        fd = fcntl.fcntl(source, fcntl.F_DUPFD, 16)
    try:
        assert os.get_inheritable(fd)
        probe.write_text(f'#!/bin/sh\nexec > "$0.result"\n[ -e /proc/self/fd/{fd} ] && echo open || echo closed\n')
        probe.chmod(0o700)
        monkeypatch.setenv("AI_Z_PROBE_PATH", str(probe))
        assert aiz.rocm_gpu_count() is None
        assert probe.with_suffix(".result").read_text().strip() == "closed"
        os.fstat(fd)
    finally:
        os.close(fd)


def test_gpu_session_and_one_shot_share_identity():
    sampler = aiz.GpuSampler()
    devices = aiz.sample_all_gpus()
    assert aiz.sample_gpu(len(devices)) is None
    for _ in range(2):
        batch = sampler.sample()
        assert len(batch) == len(devices)
        for gpu, device in zip(batch, devices):
            assert (gpu.index, gpu.vendor, gpu.pci_slot_name) == (
                device.index, device.vendor, device.pci_slot_name
            )
            assert gpu.name
            assert gpu.sm_active_pct is None or 0 <= gpu.sm_active_pct <= 100
            assert gpu.pcie_load_pct is None or 0 <= gpu.pcie_load_pct <= 100
            if gpu.vram_free_gib is not None:
                assert gpu.vram_util_pct == pytest.approx(100 * gpu.vram_used_gib / gpu.vram_total_gib)
            else:
                assert gpu.vram_util_pct is None
            assert gpu.engine_source in (None, "device", "clients")
            json.dumps(aiz.to_dict(gpu), allow_nan=False)


def test_session_can_be_polled_by_multiple_threads():
    sampler = aiz.GpuSampler()
    with ThreadPoolExecutor(max_workers=2) as pool:
        batches = list(pool.map(lambda _: sampler.sample(), range(4)))
    identity = [(gpu.index, gpu.pci_slot_name) for gpu in batches[0]]
    for batch in batches[1:]:
        assert [(gpu.index, gpu.pci_slot_name) for gpu in batch] == identity


def test_dmon_reuses_reader_and_accounts_for_consumer_time(monkeypatch):
    class Reader:
        polls = 0

        def sample(self):
            self.polls += 1
            return [self.polls]

    times = iter([0.0, 0.25, 3.0])
    sleeps = []
    monkeypatch.setattr(aiz, "GpuSampler", Reader)
    monkeypatch.setattr(aiz.time, "monotonic", lambda: next(times))
    monkeypatch.setattr(aiz.time, "sleep", sleeps.append)
    assert list(aiz.dmon(interval=1, count=3)) == [[1], [2], [3]]
    assert sleeps == [0.75]


@pytest.mark.parametrize("interval", [0, -1, float("nan"), float("inf"), True])
def test_dmon_rejects_invalid_interval(interval):
    with pytest.raises(ValueError, match="interval"):
        next(aiz.dmon(interval=interval))


@pytest.mark.parametrize("count", [0, -1, 1.5, True])
def test_dmon_rejects_invalid_count(count):
    with pytest.raises(ValueError, match="count"):
        next(aiz.dmon(count=count))


def test_metrics_can_prime_a_gpu_session(monkeypatch):
    class Reader:
        polls = 0

        def sample(self):
            self.polls += 1
            return []

    reader = Reader()
    monkeypatch.setattr(aiz, "sample_all_gpus", lambda: pytest.fail("unexpected one-shot poll"))
    metrics = aiz.Metrics(gpu_sampler=reader)
    metrics.prime()
    assert reader.polls == 1
    assert metrics.sample()["gpus"] == []
    assert reader.polls == 2


def test_cpu_cores_have_an_independent_baseline():
    def sample():
        initial = aiz.sample_cpu_cores()
        assert all(value is None for value in initial.values())
        time.sleep(0.1)
        return aiz.sample_cpu_cores()

    with ThreadPoolExecutor(max_workers=1) as pool:
        cores = pool.submit(sample).result()
    assert cores
    for index, value in cores.items():
        assert isinstance(index, int) and index >= 0
        assert value is None or 0 <= value <= 100
    assert all(isinstance(temp, float) for temp in aiz.sample_cpu_temperatures())


def test_process_sampler_reads_current_user_and_honors_limit():
    sampler = aiz.ProcessSampler()
    rows = sampler.sample()
    current = next(row for row in rows if row.pid == os.getpid())
    assert current.name
    assert current.ram_bytes >= 0
    assert current.cpu_pct == 0
    assert all(isinstance(gpu, aiz.ProcessGpuUsage) for gpu in current.gpus)
    assert json.loads(json.dumps(aiz.to_dict(current)))["pid"] == current.pid
    time.sleep(0.1)
    top = sampler.sample(limit=5)
    assert 0 < len(top) <= 5
    assert all(0 <= row.cpu_pct <= 100 for row in top)
    assert [row.cpu_pct for row in top] == sorted((row.cpu_pct for row in top), reverse=True)
    assert sampler.sample(limit=0) == []


def test_process_names_preserve_linux_bytes_and_newlines():
    subprocess.run([sys.executable, "-c", r"""
import os
import aiz
name = b"gpu)worker\n\xff"
with open("/proc/self/comm", "wb") as comm:
    comm.write(name)
row = next(p for p in aiz.ProcessSampler().sample() if p.pid == os.getpid())
assert os.fsencode(row.name) == name
assert os.fsencode(aiz.to_dict(row)["cmdline"]).endswith(b"arg-\xff")
""", b"arg-\xff"], check=True, timeout=15)


def test_hardware_and_vendor_fields():
    hw = aiz.probe_hardware()
    assert isinstance(hw.cpu_instructions, str)
    lines = hw.to_lines()
    for section in (hw.per_disk_lines, hw.per_nic_lines, hw.per_npu_lines):
        assert isinstance(section, list)
        assert all(line in lines for line in section)
    nvml = aiz.NvmlTelemetry()
    for attr in ("compute_capability", "multiprocessor_count", "mem_transfer_rate_mts",
                 "mem_bus_width_bits", "max_mem_bandwidth_gbps", "max_power_limit_watts"):
        assert getattr(nvml, attr) is None


def test_wheel_contains_type_stubs_and_executable_probe():
    package = Path(aiz.__file__).parent
    assert os.access(package / "ai-z-probe", os.X_OK)
    assert (package / "py.typed").is_file()
    assert (package / "_aiz_core.pyi").is_file()
    assert all(hasattr(aiz, name) for name in aiz.__all__)


def test_inference_rates_are_per_server_and_reset_on_gaps():
    sampler = aiz.InferenceSampler()
    counters = "vllm:generation_tokens_total 12\nvllm:prompt_tokens_total 80"
    first = sampler.sample(counters, timestamp=1)
    assert first.engine == "vLLM"
    assert first.generation_tps is None
    assert aiz.InferenceSampler().sample(counters, timestamp=2).prompt_tps is None
    live = sampler.sample(
        "vllm:generation_tokens_total 20\nvllm:prompt_tokens_total 80\n"
        "vllm:kv_cache_usage_perc 0.42\nvllm:num_requests_waiting 0",
        timestamp=3,
    )
    assert live.generation_tps == 4
    assert live.prompt_tps == 0
    assert live.queued == 0
    assert aiz.to_dict(live)["kv_pct"] == pytest.approx(42)
    assert sampler.sample(counters, timestamp=4).generation_tps is None
    assert sampler.sample("unrelated 1", timestamp=5) is None
    assert sampler.sample(counters, timestamp=6).prompt_tps is None
    with pytest.raises(ValueError, match="timestamp"):
        sampler.sample(counters, timestamp=float("nan"))


def test_inference_numbers_accept_decimal_exponents_and_reject_partial_values():
    sampler = aiz.InferenceSampler()
    prefix = "radiance:decode_tokens_per_second "
    assert sampler.sample(prefix + "1.25e2").generation_tps == 125
    for invalid in ("1,5", "0.2abc", "-1", "NaN", "Inf", "+3", "1e9999"):
        assert sampler.sample(prefix + invalid) is None


def test_rejected_scrapes_preserve_the_previous_sample():
    sampler = aiz.InferenceSampler()
    counter = "vllm:generation_tokens_total "
    sampler.sample(counter + "5", timestamp=10)
    for t in (10, 3, float("inf")):
        with pytest.raises(ValueError, match="timestamp"):
            sampler.sample(counter + "50", timestamp=t)
    for name in (counter, "radiance:decode_tokens_total "):
        with pytest.raises(ValueError, match="llama.cpp"):
            sampler.sample(name + "40", slots='[{"is_processing":false}]', timestamp=12)
    assert sampler.sample(counter + "55", timestamp=12).generation_tps == 25
    assert sampler.sample(counter + "60").generation_tps is None
    assert sampler.sample(counter + "70", timestamp=0).generation_tps is None


def test_inference_rejects_unrelated_histogram_series_and_overflow():
    sampler = aiz.InferenceSampler()
    for t, scale in enumerate((1, 2)):
        sample = sampler.sample(
            f'vllm:time_to_first_token_seconds_sum{{engine="0"}} {scale}\n'
            f'vllm:time_to_first_token_seconds_count{{engine="1"}} {scale}\n'
            f'vllm:generation_tokens_total {scale}e307',
            timestamp=t / 100,
        )
        assert sample.mean_first_ms is None
        assert sample.ttft_ms is None
        assert sample.generation_tps is None


def test_slots_reset_after_a_server_restart():
    sampler = aiz.InferenceSampler()
    for t, start, expected in [(0, 100, None), (1, 100, 10), (2, 101, None)]:
        slot = {"id": 1, "id_task": 1, "is_processing": True, "n_decoded": 10 * t}
        sample = sampler.sample(f"process_start_time_seconds {start}",
                                slots=json.dumps([slot]), timestamp=t)
        assert sample.generation_tps == expected


def test_llama_slots_keep_completed_and_live_rates_separate():
    sampler = aiz.InferenceSampler()
    slot = {"id": 1, "id_task": 2, "is_processing": True, "n_decoded": 10}
    first = sampler.sample(slots=json.dumps([slot]), timestamp=0)
    assert first.engine == "llama.cpp"
    assert first.generation_tps is None
    slot["n_decoded"] += 5
    live = sampler.sample("llamacpp:predicted_tokens_seconds 8",
                          slots=json.dumps([slot]), timestamp=0.5)
    assert live.generation_tps == 10
    assert live.last_generation_tps == 8
    assert live.source == "slots + metrics"
    assert sampler.sample(slots="malformed", timestamp=1) is None
    idle = sampler.sample(slots='[{"is_processing":false}]', timestamp=2)
    assert idle.active == idle.generation_tps == 0
