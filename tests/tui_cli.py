"""Exercise themes, idle redraws, shutdown and pending benchmarks in an actual terminal."""
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time


def exercise(tmp, mode):
    config = tmp / "ai-z"
    config.mkdir()
    refresh = 200 if mode == "idle" else 5000
    (config / "config.ini").write_text(f"refreshMs={refresh}\nlanguage=en\n")
    env = {**os.environ, "XDG_CONFIG_HOME": str(tmp), "TERM": "xterm-256color"}
    env.pop("AI_Z_TUI_SMOKE_MS", None)
    if mode == "theme":
        env["COLORTERM"] = "truecolor"
    elif mode == "idle":
        env["AI_Z_TUI_SMOKE_MS"] = "1500"
    elif mode == "pending":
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
                if mode == "theme":
                    # A config without a theme starts in Tokyo Night before any input.
                    wait_for(lambda: b"48;2;26;27;38" in output and b"38;2;192;202;245" in output, 2)
                    os.write(main, b"c\t")  # Appearance
                    wait_for(lambda: b"Tokyo Night" in output, 2)
                    for name, background in (
                        ("Catppuccin Mocha", b"48;2;30;30;46"),
                        ("Gruvbox Dark", b"48;2;40;40;40"),
                        ("Nord", b"48;2;46;52;64"),
                        ("Dracula", b"48;2;40;42;54"),
                        ("Rosé Pine Dawn", b"48;2;250;244;237"),
                    ):
                        output.clear()
                        os.write(main, b" ")
                        wait_for(lambda: name.encode() in output and background in output, 2)
                    assert b"38;2;87;82;121" in output  # Dawn uses dark text
                    os.write(main, b"s")
                    wait_for(lambda: "colorTheme=rose-pine-dawn" in (config / "config.ini").read_text(), 2)
                if mode == "idle":
                    # Redraw and exit without a single keystroke. Each poll
                    # contributes one timestamp shared by all its GPU rows.
                    wait_for(lambda: process.poll() is not None, 5)
                    assert process.returncode == 0, output[-800:]
                    assert len(set(re.findall(rb"\d\d:\d\d:\d\d\.\d{3}", output))) >= 2
                    return
                if mode == "pending":
                    os.write(main, b"\x1bOR")  # F3
                    wait_for(lambda: b"Detecting hardware for benchmarks" in output, 2)
                    os.write(main, b"\x1bOP")  # F1
                    wait_for(lambda: b"www.ai-z.org/docs/" in output, 2)
                    (tmp / "resume").touch()
                    wait_for(lambda: (tmp / "resumed").exists(), 2)
                os.write(main, b"q")
                wait_for(lambda: process.poll() is not None, 6 if mode == "pending" else 2.5)
                assert process.returncode == 0, output[-800:]
            finally:
                if process.poll() is None:
                    process.kill()
    finally:
        os.close(main)
        os.close(slave)


for scenario in ("quit", "pending", "idle", "theme"):
    with tempfile.TemporaryDirectory() as directory:
        exercise(Path(directory), scenario)
