"""Exercise normal FTXUI shutdown during a long refresh interval."""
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


with tempfile.TemporaryDirectory() as tmp:
    config = Path(tmp, "ai-z")
    config.mkdir()
    (config / "config.ini").write_text("refreshMs=5000\n")
    env = {**os.environ, "XDG_CONFIG_HOME": tmp, "TERM": "xterm-256color"}
    main, slave = pty.openpty()
    try:
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 32, 120, 0, 0))
        with subprocess.Popen([sys.argv[1], "--debug", "--view", sys.argv[2]],
                              env=env, stdin=slave, stdout=slave, stderr=slave) as process:
            output = bytearray()
            started = time.monotonic()
            sent = None
            try:
                while process.poll() is None:
                    now = time.monotonic()
                    if not sent and b"\x1b[?1049h" in output and now - started > 0.5:
                        os.write(main, b"q")
                        sent = now
                    if (sent and now - sent > 2.5) or now - started > 10:
                        raise AssertionError("dashboard did not exit promptly", output[-500:])
                    if select.select([main], [], [], 0.02)[0]:
                        output.extend(os.read(main, 8192))
                assert sent and process.returncode == 0, output[-500:]
            finally:
                if process.poll() is None:
                    process.kill()
    finally:
        os.close(main)
        os.close(slave)
