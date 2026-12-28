"""Exercise shutdown and pending benchmark navigation in an actual terminal."""
import fcntl
import os
from pathlib import Path
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time


def exercise(tmp, pending):
    config = tmp / "ai-z"
    config.mkdir()
    (config / "config.ini").write_text("refreshMs=5000\nlanguage=en\n")
    env = {**os.environ, "XDG_CONFIG_HOME": str(tmp), "TERM": "xterm-256color"}
    if pending:
        # Make the hardware probe wait for a UI response. A synchronous
        # navigation handler would time out before rendering the pending view.
        uname = tmp / "uname"
        uname.write_text("""#!/bin/sh
while [ ! -e "$XDG_CONFIG_HOME/resume" ]; do sleep 0.01; done
echo ready > "$XDG_CONFIG_HOME/resumed"
echo linux-test
""")
        uname.chmod(0o700)
        env.update(PATH=f"{tmp}:{env['PATH']}", AI_Z_PROBE_PATH=str(tmp / "missing"))

    main, slave = pty.openpty()
    try:
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 32, 120, 0, 0))
        with subprocess.Popen([sys.argv[1], "--debug", "--view", sys.argv[2]],
                              env=env, stdin=slave, stdout=slave, stderr=slave) as process:
            output = bytearray()

            def wait_for(condition, timeout):
                deadline = time.monotonic() + timeout
                while True:
                    exited = process.poll() is not None
                    if condition():
                        return
                    if exited or time.monotonic() > deadline:
                        raise AssertionError("unexpected terminal state", process.poll(), output[-800:])
                    if select.select([main], [], [], 0.02)[0]:
                        output.extend(os.read(main, 8192))

            try:
                started = time.monotonic()
                wait_for(lambda: b"\x1b[?1049h" in output and time.monotonic() - started > 0.5, 8)
                if pending:
                    os.write(main, b"\x1bOR")  # F3
                    wait_for(lambda: b"Detecting hardware for benchmarks" in output, 2)
                    os.write(main, b"\x1bOP")  # F1
                    wait_for(lambda: b"www.ai-z.org/docs/" in output, 2)
                    (tmp / "resume").touch()
                    wait_for(lambda: (tmp / "resumed").exists(), 2)
                os.write(main, b"q")
                wait_for(lambda: process.poll() is not None, 6 if pending else 2.5)
                assert process.returncode == 0, output[-800:]
            finally:
                if process.poll() is None:
                    process.kill()
    finally:
        os.close(main)
        os.close(slave)


for pending in (False, True):
    with tempfile.TemporaryDirectory() as directory:
        exercise(Path(directory), pending)
