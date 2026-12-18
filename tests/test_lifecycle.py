#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Exercise the locked entry point on Linux, with the real SDK in check mode.

Usage: python3 tests/test_lifecycle.py <native-test-executable>
No display, head unit, network, or vehicle data is used.
"""

import os
from pathlib import Path
import re
import select
import signal
import subprocess
import sys
import tempfile
import time


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def read_log(log):
    # Do not change the file offset shared with the child writing its logs.
    return os.pread(log.fileno(), 65536, 0).decode("utf-8", "replace")


def wait_for_ready_bytes(reader, count, deadline):
    data = b""
    while len(data) < count:
        left = deadline - time.monotonic()
        require(left > 0 and select.select([reader], [], [], left)[0],
                "timed out waiting for READY/heartbeat")
        chunk = os.read(reader.fileno(), 64)
        require(chunk and all(c == ord("R") for c in chunk), "invalid or missing READY byte")
        data += chunk
    return len(data)


def run_case(binary, reject_ready):
    env = {k: v for k, v in os.environ.items() if not k.startswith("NBT_") and k != "DISPLAY"}
    env.update(NBT_LAUNCH="check", NBT_SETTING_DEBUG_LOG="on")
    r, w = os.pipe()
    with (os.fdopen(r, "rb", buffering=0) as reader,
          os.fdopen(w, "wb", buffering=0) as writer,
          tempfile.TemporaryFile() as lease,
          tempfile.TemporaryFile() as log):
        # A valid but read-only ready descriptor makes the real SDK's write fail.
        ready_fd = (reader if reject_ready else writer).fileno()
        args = [str(binary), "--ready-fd", str(ready_fd), "--lease-fd", str(lease.fileno())]
        start = time.monotonic()
        child = subprocess.Popen(args, env=env, stdout=log, stderr=log,
                                 pass_fds=(ready_fd, lease.fileno()))
        writer.close()
        try:
            if reject_ready:
                require(child.wait(timeout=5) == 1, "invalid READY channel returned success")
                output = read_log(log)
                require("first frame " in output and "manager did not accept READY" in output
                        and "ready, " not in output, "wrong failure or false READY log")
                return

            count = wait_for_ready_bytes(reader, 1, start + 5)
            # The SDK can issue its first tick immediately after the initial R.
            # A third byte demonstrates a *later* tick during an unchanged frame.
            if count < 3:
                wait_for_ready_bytes(reader, 3 - count, time.monotonic() + 3)
            output = read_log(log)
            require(re.search(r"first frame [0-9a-f]{8}\b.*?ready, ", output, re.S),
                    "no successful offscreen first frame before READY")
            # The test signal exercises the repaint path without presenting a window.
            child.send_signal(signal.SIGUSR1)
            deadline = time.monotonic() + 3
            while "SHOW: dashboard repainted" not in read_log(log):
                require(child.poll() is None and time.monotonic() < deadline, "no SHOW repaint")
                time.sleep(0.02)
            child.terminate()
            require(child.wait(timeout=3) == 0, "manager stop was not a clean exit")
        except Exception as error:
            raise RuntimeError(f"{error}\n{read_log(log)}") from error
        finally:
            if child.poll() is None:
                child.kill()
                child.wait()


def main():
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} <native locked-target executable>")
    binary = Path(sys.argv[1]).resolve()
    run_case(binary, reject_ready=False)
    run_case(binary, reject_ready=True)
    print("PASS: offscreen first frame, READY, idle heartbeat, SHOW redraw, clean stop, rejected READY")


if __name__ == "__main__":
    main()
