"""Run against the compiled CLI with an isolated vendor library."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile

cli, fixture, nvml = sys.argv[1:]
os.environ["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, [fixture, os.getenv("LD_LIBRARY_PATH")]))


def run(*options, stdout=subprocess.PIPE):
    return subprocess.run([cli, "--snapshot", *options], stdout=stdout, stderr=subprocess.PIPE, timeout=8)


def stream(*options):
    with subprocess.Popen([cli, "--snapshot", *options], stdout=subprocess.PIPE) as process:
        try:
            for _ in range(3):
                assert json.loads(process.stdout.readline())["devices"]
            process.send_signal(signal.SIGINT)
            rest, _ = process.communicate(timeout=5)
            assert process.returncode == 0
            for line in rest.splitlines():
                assert json.loads(line)["devices"]
        finally:
            if process.poll() is None:
                process.kill()


for value in ["-1", "0", "9", "100ms", "100.5", "9999999999999", ""]:
    assert run("--snapshot-loop=" + value).returncode == 1
    assert run("--snapshot-loop", value).returncode == 1
for args in [("--format",), ("--format=ini",), ("--snapshot-loop", "--snapshot-loop")]:
    assert run(*args).returncode == 1

with open("/dev/full", "wb") as full:
    assert run(stdout=full).returncode == 1
    assert run("--snapshot-loop=100", stdout=full).returncode == 1

os.environ["AI_Z_FIXTURE_FAIL"] = "power"
one = run("--format=json")
assert one.returncode == 0
devices = json.loads(one.stdout)["devices"]
assert any(d["device_type"] == "cpu" for d in devices)
gpu = next((d for d in devices if d["device_name"] == "AI-Z fixture"), None)
if nvml == "ON":
    assert gpu and "power_draw" not in gpu
    assert gpu["gpu_util"] == "37%" and gpu["pcie_rx"] == "1024.0 MiB/s"
    os.environ["AI_Z_FIXTURE_FAIL"] = "rx"
    devices = json.loads(run().stdout)["devices"]
    gpu = next(d for d in devices if d["device_name"] == "AI-Z fixture")
    assert gpu["pcie_tx"] == "0.0 MiB/s"
    assert "pcie_rx" not in gpu and "pcie_total" not in gpu
    del os.environ["AI_Z_FIXTURE_FAIL"]
else:
    assert gpu is None

with tempfile.TemporaryDirectory() as tmp:
    names = Path(tmp) / "names"
    os.environ["AI_Z_FIXTURE_NAMES"] = str(names)
    stream("--snapshot-loop", "50")
    stream("--snapshot-loop=50")
    stream("--snapshot-loop", "--format", "json")
    if nvml == "ON":
        assert names.read_bytes() == b"...", "expected one metadata lookup per session"
