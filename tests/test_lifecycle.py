#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The locked entry point, real SDK, no vehicle or network.

A check launch is always headless. With xvfb-run/Xvfb installed, also use an
isolated software-rendered user surface for SHOW, live settings and BACK. The
ambient DISPLAY is never used. Run: python3 tests/test_lifecycle.py <binary>
"""
from contextlib import contextmanager
import errno
import fcntl
import os
from pathlib import Path
import re
import select
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time


def require(test, message):
    if not test:
        raise RuntimeError(message)


def until(test, message, seconds=3):
    deadline = time.monotonic() + seconds
    while not test():
        require(time.monotonic() < deadline, message)
        time.sleep(.02)


def read_beat(reader, deadline):
    left = deadline - time.monotonic()
    require(left > 0 and select.select([reader], [], [], left)[0],
            "Manager timed out waiting for READY/heartbeat")
    data = os.read(reader.fileno(), 64)
    require(data and data == b"R" * len(data), "invalid or missing READY/heartbeat byte")


def child_cpu_seconds(child):
    # Linux process utime/stime; use the last ") " to skip comm safely.
    parts = Path(f"/proc/{child.pid}/stat").read_text().rsplit(") ", 1)[1].split()
    return (int(parts[11]) + int(parts[12])) / os.sysconf("SC_CLK_TCK")


class Launch:
    def __init__(self, child, reader, lease, log, start):
        self.child, self.reader, self.lease, self.log, self.start = child, reader, lease, log, start

    def output(self):
        # The child writes the same open file; don't move its offset.
        return os.pread(self.log.fileno(), 65536, 0).decode("utf-8", "replace")

    def ready(self):
        read_beat(self.reader, self.start + 5)  # real Manager deadline starts at launch
        until(lambda: "ready, " in self.output(), "no success log after READY")
        try:
            fcntl.lockf(self.lease, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            require(error.errno in (errno.EACCES, errno.EAGAIN), "unexpected lease error")
        else:
            raise RuntimeError("READY without a held shared lease")

    def stop(self):
        self.child.terminate()
        require(self.child.wait(timeout=3) == 0, "unclean exit on Manager stop")


@contextmanager
def launch(binary, *, mode="check", reject_ready=False, options=None, display=None, controller=None, page_fd=None):
    env = {k: v for k, v in os.environ.items() if not k.startswith("NBT_") and k != "DISPLAY"}
    env.update(NBT_LAUNCH=mode, NBT_SETTING_DEBUG_LOG="on")
    env.update(options or {})
    if display is not None:
        env.update(DISPLAY=display, LIBGL_ALWAYS_SOFTWARE="1")
    r, w = os.pipe()
    with (os.fdopen(r, "rb", buffering=0) as reader,
          os.fdopen(w, "wb", buffering=0) as writer,
          tempfile.TemporaryFile() as lease,
          tempfile.TemporaryFile() as log):
        ready_fd = (reader if reject_ready else writer).fileno()
        inherited = (ready_fd, lease.fileno())
        if controller is not None:
            inherited += (controller.fileno(),)
            env["NBT_CONTROLLER_FD"] = str(controller.fileno())
        if page_fd is not None:  # the phone page's file, as NBT Manager passes it
            inherited += (page_fd,)
            env["NBT_COMPANION_FD"] = str(page_fd)
        start = time.monotonic()
        child = subprocess.Popen([str(binary), "--ready-fd", str(ready_fd),
                                  "--lease-fd", str(lease.fileno())], env=env,
                                 stdout=log, stderr=log, pass_fds=inherited)
        writer.close()
        app = Launch(child, reader, lease, log, start)
        try:
            yield app
        except Exception as error:
            raise RuntimeError(f"{error}\n{app.output()}") from error
        finally:
            if child.poll() is None:
                child.kill()
                child.wait()


def source_description():
    # The package description is input data only, not an installed package.
    path = Path(__file__).resolve().parents[1] / "release/package.args"
    lines = [s for s in path.read_text(encoding="ascii").splitlines() if s and not s.startswith("#") and s != "--text="]  # an empty text line
    require(len(lines) % 2 == 0, "missing package-description argument")
    fields = list(zip(lines[::2], lines[1::2]))
    for name, expected in (("--app", "methanol"), ("--compat", "nbt_6.5_armv7"),
                           ("--bridge", "1.24"), ("--bridge-uses", "show,controller"),
                           ("--bridge-optional", "status,live-settings,car-data,diag,companion,number-keys"),
                           ("--bridge-cds", "sensors.fuel"), ("--bridge-diag", "12:read+mhd-monitor")):
        require([v for k, v in fields if k == name] == [expected], f"unexpected {name}")
    require(all(k in {"--app", "--compat", "--bridge", "--bridge-uses", "--bridge-optional",
                      "--bridge-cds", "--bridge-diag", "--setting", "--text", "--property", "--icon", "--name"} for k, _ in fields),
            "unexpected capability, key, binary or package action")
    settings = [v for k, v in fields if k == "--setting"]
    require(sorted(settings) == sorted(["accent|Accent color|orange|orange,blue,green,ultraviolet,red,yellow",
                                        "debug_log|Debug log|off|off,on"]), "unexpected Manager settings")
    return ("orange", "blue", "green", "ultraviolet", "red", "yellow")


def headless_cases(binary):
    digests = {}
    for color in (*source_description(), None, "unknown"):
        with launch(binary, options={"NBT_SETTING_ACCENT": color} if color else {}) as app:
            app.ready()
            match = re.search(r"first frame ([0-9a-f]{8})\b.*?ready, ", app.output(), re.S)
            require(match, "READY before a successful diagnostic check frame")
            digests[color] = match.group(1)
            if color is None:
                # The Manager specifies that a check never takes the screen or
                # controller, even if a SHOW arrives. Keep beating while idle.
                app.child.send_signal(signal.SIGUSR1)
                started = time.monotonic()
                initial_cpu = child_cpu_seconds(app.child)
                while time.monotonic() - started < 3:
                    read_beat(app.reader, time.monotonic() + 3)
                idle_cpu = child_cpu_seconds(app.child) - initial_cpu
                elapsed = time.monotonic() - started
                require(idle_cpu < elapsed / 5, f"busy idle loop: {idle_cpu:.2f}s CPU in {elapsed:.2f}s")
                require("SHOW:" not in app.output(), "health check handled a SHOW")
                # Closing the heartbeat pipe must release the lease and exit,
                # without an external signal or a blocked extra wait.
                app.reader.close()
                require(app.child.wait(timeout=3) == 0, "ignored a lost Manager heartbeat pipe")
                fcntl.lockf(app.lease, fcntl.LOCK_EX | fcntl.LOCK_NB)
            else:
                app.stop()
    require(len({digests[c] for c in source_description()}) == 6, "accent did not change real frame pixels")
    require(digests[None] == digests["orange"] == digests["unknown"], "unsafe/missing accent fallback")
    with launch(binary, reject_ready=True) as app:
        require(app.child.wait(timeout=5) == 1, "invalid READY channel returned success")
        require("first frame " in app.output() and "manager did not accept READY" in app.output()
                and "ready, " not in app.output(), "false success after rejected READY")
    for mode, opts in [("unknown", {}), ("user", {"NBT_BRIDGE_CAPS": "show"}),
                       ("user", {"NBT_SURFACE": "1291"})]:
        with launch(binary, mode=mode, options=opts) as app:
            require(app.child.wait(timeout=5) == 1 and "no granted Manager" in app.output()
                    and "ready, " not in app.output(), "reported a screen with no grant")
    with launch(binary, mode="user", options={"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show"}) as app:
        require(app.child.wait(timeout=5) == 1 and "could not open dashboard" in app.output()
                and "ready, " not in app.output(), "reported a screen when graphics failed")
    print("PASS: six real first-frame accents, fallback, READY/lease, 3s healthy/low-CPU idle, "
          "ignored check SHOW, closed bridge, clean stop, rejected READY and missing surface")


@contextmanager
def x11_pixel():
    # Only used on the test's fresh 24-bit X server. Read the real presented
    # frame, not the app's settings or its internal offscreen draw buffer.
    import ctypes as c
    x = c.CDLL("libX11.so.6")
    ptr, ul, ui, si = c.c_void_p, c.c_ulong, c.c_uint, c.c_int
    def bind(name, result, *args):
        fn = getattr(x, name)
        fn.argtypes, fn.restype = args, result
        return fn
    op = bind("XOpenDisplay", ptr, c.c_char_p)
    root = bind("XDefaultRootWindow", ul, ptr)
    img = bind("XGetImage", ptr, ptr, ul, si, si, ui, ui, ul, si)
    pixel = bind("XGetPixel", ul, ptr, si, si)
    free = bind("XDestroyImage", si, ptr)
    close = bind("XCloseDisplay", si, ptr)
    d = op(None)
    require(d, "isolated X server did not start")
    try:
        def read(xpos, ypos):
            source = img(d, root(d), xpos, ypos, 1, 1, ul(-1), 2)  # ZPixmap
            require(source, "XGetImage failed")
            try:
                return pixel(source, 0, 0) & 0xffffff
            finally:
                free(source)
        yield read
    finally:
        close(d)


def controller_cases(binary, display=None):
    # Real SDK-decoded controller datagrams; no vehicle data or network here.
    back, option = 1 << 2, 1 << 3  # pinned SDK include/nbt/controller_wire.h
    # Held for: a tap, a firm press (longer than the SDK's tap), until it closes.
    for held in (.08, .7, None):
        hold = held is None
        sender, receiver = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller"}
        with (sender, receiver,
              launch(binary, mode="user", options=options, display=display, controller=receiver) as app):
            sender.settimeout(1)
            def send(seq, keys=0, rotation=0):
                # Magic C, version 1, connected, reserved, sequence, keys, detents.
                sender.sendall(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, keys, rotation))
            app.ready()
            send(1, back)  # a button held when launch starts must not count
            send(2)
            send(3, option)  # OPTION opens the fuel settings ...
            send(4)
            send(5, option)  # ... and OPTION again returns to the dashboard
            send(6, rotation=1)  # turning on the dashboard must not exit
            start = time.monotonic()
            send(7, back, rotation=1)
            if not hold:
                time.sleep(held)
                require(app.child.poll() is None, "BACK exited before release")
                send(8, rotation=1)
            require(app.child.wait(timeout=5) == 0, "BACK did not cleanly return to iDrive")
            reason = "quit requested: closing" if hold else "BACK tapped: closing"
            require(reason in app.output(), f"wrong exit for {'held' if hold else 'tapped'} BACK")
            if hold:
                require(time.monotonic() - start >= 1, "BACK hold was treated as an immediate exit")
            fcntl.lockf(app.lease, fcntl.LOCK_EX | fcntl.LOCK_NB)
    print("PASS: isolated real SDK controller BACK tap, firm press and hold; clean exit and lease release", flush=True)


def lost_back_case(binary, display):
    # The controller's link drops while BACK is down, after a tap's or a firm
    # press's time: the keys are released, but nobody let go. The app stays,
    # and the next real press still closes it.
    back = 1 << 2
    for held in (.08, .7):
        sender, receiver = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller"}
        with (sender, receiver,
              launch(binary, mode="user", options=options, display=display, controller=receiver) as app):
            def send(seq, keys=0, connected=1):
                sender.sendall(struct.pack("<BBBBIIi", 0x43, 1, connected, 0, seq, keys, 0))
            app.ready()
            send(1)
            send(2, back)
            time.sleep(held)
            send(3, connected=0)
            time.sleep(.5)
            require(app.child.poll() is None and "closing" not in app.output(), "a lost controller link closed the app")
            send(4)
            send(5, back)
            time.sleep(.1)
            send(6)
            require(app.child.wait(timeout=5) == 0 and "BACK tapped: closing" in app.output(),
                    "BACK did nothing after the link came back")
    print("PASS: a controller link lost while BACK is down is not a press; the next press closes", flush=True)


def second_push_case(binary, display):
    # An entry in iDrive pushed twice: the second push, read once the page is
    # up or back, must not press the button the knob is on (the first target
    # button: it would change the target). Half a second later a push counts.
    push = 1
    with x11_pixel() as pixel:
        grid = [(x, y) for x in range(40, 1280, 40) for y in range(60, 440, 20)]
        for kind in ("start", "show", "pause"):
            sender, receiver = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
            options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller"}
            with (sender, receiver,
                  launch(binary, mode="user", options=options, display=display, controller=receiver) as app):
                seq = 0
                def send(keys=0):
                    nonlocal seq
                    seq += 1
                    sender.sendall(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, keys, 0))
                def press():
                    send(push)
                    send()
                seen = lambda: [pixel(*at) for at in grid]
                if kind == "start":
                    send(push)  # the first push, still down as the app starts
                    press()
                app.ready()
                send()
                if kind == "start":
                    before = seen()
                    press()
                elif kind == "show":
                    time.sleep(.8)
                    before = seen()
                    app.child.send_signal(signal.SIGUSR1)
                    until(lambda: "SHOW: dashboard repainted" in app.output(), "no SHOW")
                    press()
                else:
                    time.sleep(.8)
                    before = seen()
                    app.child.send_signal(signal.SIGSTOP)
                    press()  # as iDrive took the screen
                    time.sleep(3.2)
                    app.child.send_signal(signal.SIGCONT)
                time.sleep(.3)
                require(seen() == before, f"a second push on the app's entry pressed a button ({kind})")
                time.sleep(.5)
                press()
                until(lambda: seen() != before, f"a push did nothing once the page was up ({kind})")
                app.stop()
    print("PASS: a push from before the page is up or back presses nothing; later ones count", flush=True)


def loop_passes(child):
    # Each rest of the main loop gives up the CPU once.
    status = Path(f"/proc/{child.pid}/status").read_text()
    return int(re.search(r"^voluntary_ctxt_switches:\s*(\d+)", status, re.M).group(1))


def input_wait_case(binary, display):
    # Input wakes the app at once; a lost controller link, which leaves its
    # descriptor readable for good, must not turn that into a busy loop.
    option = 1 << 3
    sender, receiver = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
    options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller"}
    with (sender, receiver, x11_pixel() as pixel,
          launch(binary, mode="user", options=options, display=display, controller=receiver) as app):
        app.ready()
        spot = lambda: (pixel(800, 200), pixel(100, 120), pixel(300, 95))
        seq, waits = 1, []
        sender.sendall(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, 0, 0))
        for i in range(21):
            time.sleep(.11 + .007 * (i % 5))
            before, start = spot(), time.monotonic()
            for keys in (option, 0):
                seq += 1
                sender.sendall(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, keys, 0))
            while spot() == before:
                require(time.monotonic() - start < 1, "OPTION did not change the screen")
            waits.append(time.monotonic() - start)
        time.sleep(.3)
        def rate(seconds=2):
            passes = loop_passes(app.child)
            time.sleep(seconds)
            return (loop_passes(app.child) - passes) / seconds
        idle = rate()
        receiver.shutdown(socket.SHUT_RDWR)  # the same socket as the app's
        cpu = child_cpu_seconds(app.child)
        lost = rate()
        require(child_cpu_seconds(app.child) - cpu < .4, "busy loop after a lost controller link")
        # Never below one pass per 50 ms wait; the 25 ms rests bound it above.
        require(10 < idle < 40 and 10 < lost < 100, f"unexpected pace: {idle:.0f}/s idle, {lost:.0f}/s after a lost link")
        app.stop()
    print(f"PASS: input wakes the loop (press to screen {sorted(waits)[10] * 1000:.0f} ms, median of 21); "
          f"{idle:.0f} passes/s idle, {lost:.0f}/s after a lost controller link", flush=True)


def phone_page_case(binary, display):
    # The page NBT Manager's phone app reads: a sequence line, then widgets.
    # A user launch writes it; a health check has no page even if one is offered.
    with tempfile.TemporaryDirectory() as scratch:
        events = Path(scratch) / "events"
        events.touch()
        options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller,companion",
                   "NBT_COMPANION_EVENTS": str(events), "XDG_CACHE_HOME": scratch}
        for mode in ("user", "check"):
            path = Path(scratch) / mode
            with path.open("w+b") as source:
                fd = fcntl.fcntl(source.fileno(), fcntl.F_DUPFD_CLOEXEC, 11)
            with (os.fdopen(fd, "w+b") as page,
                  launch(binary, mode=mode, display=display if mode == "user" else None, options=options,
                         page_fd=page.fileno()) as app):
                require(fd == 11, "NBT Manager's page descriptor, 11, is in use")
                app.ready()
                if mode == "check":
                    time.sleep(1.5)
                    require(not path.read_bytes() and "phone page" not in app.output(), "health check wrote a phone page")
                else:
                    until(lambda: path.read_text().endswith("\n"), "no phone page written")
                    sequence, *widgets = path.read_text().splitlines()
                    require(sequence.isdecimal() and widgets[0] == "title\tMEthanol", "malformed phone page")
                    require(any(w.startswith("text\tEthanol in tank: --") for w in widgets), "no ethanol line")
                    require({w.split("\t")[0] for w in widgets} <= {"title", "text", "progress"},
                            "the phone page must stay read only")
                app.stop()
    print("PASS: read-only phone page written by a user launch, none in a health check", flush=True)


def refused_frame_case(binary, display):
    # A display that refuses frames for a moment costs a wait, never the app;
    # READY comes only after a frame it took. (LD_PRELOAD: tests/refuse_swap.c)
    shim = binary.parent / "refuse-swap.so"
    require(shim.is_file(), "refuse-swap.so is not built")
    with tempfile.TemporaryDirectory() as scratch, x11_pixel() as pixel:
        refuse, path = Path(scratch) / "refuse", Path(scratch) / "settings"
        path.touch(mode=0o600)
        path.write_text("NBTVALUES1\naccent=blue\n", encoding="ascii")
        options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller,live-settings,status",
                   "NBT_SETTINGS_FILE": str(path), "XDG_CACHE_HOME": scratch,
                   "LD_PRELOAD": str(shim), "ME_TEST_REFUSE": str(refuse)}
        refuse.touch()
        with launch(binary, mode="user", display=display, options=options) as app:
            until(lambda: "refused the first frame" in app.output(), "first refusal not noticed", 4)
            require("ready, " not in app.output() and not select.select([app.reader], [], [], 0)[0],
                    "READY for a frame the display refused")
            refuse.unlink()
            app.ready()
            until(lambda: pixel(80, 51) == 0x00a3ff, "the frame tried again was not shown")
            refuse.touch()
            path.write_text("NBTVALUES1\naccent=red\n", encoding="ascii")
            until(lambda: "refused a frame; trying again" in app.output(), "later refusal not noticed")
            time.sleep(1)
            require(app.child.poll() is None and pixel(80, 51) == 0x00a3ff, "stopped on a passing refusal")
            refuse.unlink()
            until(lambda: pixel(80, 51) == 0xff1435, "the refused frame was never shown")
            app.stop()
        refuse.touch()
        with launch(binary, mode="user", display=display, options=options) as app:
            require(app.child.wait(timeout=5) == 1 and "first dashboard frame failed" in app.output()
                    and "ready, " not in app.output(), "READY from a display that shows nothing")
            require(time.monotonic() - app.start < 4.5, "gave up too late for the READY deadline")
        with launch(binary, mode="user", display=display, options=options) as app:
            until(lambda: "refused the first frame" in app.output(), "first refusal not noticed", 4)
            app.stop()  # a stop while waiting for the display is clean
    print("PASS: refused frames are tried again, READY waits for one shown, a dead display gives up", flush=True)


def pause_case(binary, display):
    # NBT Manager pauses an app with SIGSTOP and resumes it with SIGCONT. After
    # a pause: same page, still beating, input works; also with frames refused
    # or a burst of input waiting. A stop sent during a pause ends it cleanly.
    option = 1 << 3
    sender, receiver = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
    with tempfile.TemporaryDirectory() as scratch, sender, receiver, x11_pixel() as pixel:
        refuse = Path(scratch) / "refuse"
        options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller", "XDG_CACHE_HOME": scratch,
                   "LD_PRELOAD": str(binary.parent / "refuse-swap.so"), "ME_TEST_REFUSE": str(refuse)}
        with launch(binary, mode="user", display=display, options=options, controller=receiver) as app:
            app.ready()
            spot = lambda: (pixel(800, 200), pixel(100, 120), pixel(300, 95))
            seq = 0
            def send(keys=0, rotation=0):
                nonlocal seq
                seq += 1
                sender.sendall(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, keys, rotation))
            def toggle():
                send(option)
                send()
            send()
            time.sleep(.2)
            dashboard = spot()
            toggle()
            until(lambda: spot() != dashboard, "OPTION did not open the settings")
            time.sleep(.2)
            settings = spot()
            for pause in (.3, 4):
                app.child.send_signal(signal.SIGSTOP)
                time.sleep(pause)
                app.child.send_signal(signal.SIGCONT)
                while select.select([app.reader], [], [], 0)[0]:  # beats from before the pause
                    os.read(app.reader.fileno(), 64)
                read_beat(app.reader, time.monotonic() + 3)
                require(spot() == settings, "a pause changed the page")
                toggle()
                until(lambda: spot() == dashboard, "input lost after a pause")
                toggle()
                until(lambda: spot() == settings, "input lost after a pause")
            # A page change the display refuses is shown once it takes frames again.
            refuse.touch()
            toggle()
            time.sleep(.5)
            require(app.child.poll() is None and spot() == settings, "a refused page change stopped the app")
            app.child.send_signal(signal.SIGSTOP)
            for _ in range(40):  # turned and pressed while paused
                send(rotation=1)
            refuse.unlink()
            app.child.send_signal(signal.SIGCONT)
            until(lambda: spot() == dashboard or spot() != settings, "the refused page was never shown")
            require(app.child.poll() is None, "a burst of input after a pause stopped the app")
            app.child.send_signal(signal.SIGSTOP)
            app.child.terminate()
            app.child.send_signal(signal.SIGCONT)
            require(app.child.wait(timeout=3) == 0, "unclean exit when stopped during a pause")
    print("PASS: pause and resume keep the page and the input, also with refused frames; clean stop", flush=True)


def visible_case(binary):
    # Called only as the child of xvfb-run, never on the caller's own display.
    with tempfile.TemporaryDirectory() as scratch, x11_pixel() as pixel:
        path = Path(scratch) / "settings"
        path.touch(mode=0o600)
        path.write_text("NBTVALUES1\naccent=blue\n", encoding="ascii")
        options = {"NBT_SURFACE": "1291", "NBT_BRIDGE_CAPS": "show,controller,live-settings,status",
                   "NBT_SETTING_ACCENT": "green", "NBT_SETTINGS_FILE": str(path), "XDG_CACHE_HOME": scratch}
        with launch(binary, mode="user", display=os.environ["DISPLAY"], options=options) as app:
            app.ready()
            until(lambda: pixel(80, 51) == 0x00a3ff, "startup snapshot not painted on the user surface")
            locked_preset = pixel(110, 375)
            path.write_text("NBTVALUES1\naccent=red", encoding="ascii")  # incomplete
            until(lambda: "live settings not applied" in app.output(), "torn snapshot not rejected")
            require(pixel(80, 51) == 0x00a3ff, "bad snapshot affected the last good appearance")
            path.write_text("NBTVALUES1\naccent=red\n", encoding="ascii")
            until(lambda: pixel(80, 51) == 0xff1435, "live Manager accent was not repainted")
            app.child.send_signal(signal.SIGUSR1)
            until(lambda: "SHOW: dashboard repainted" in app.output(), "user SHOW was not repainted")
            require(pixel(80, 51) == 0xff1435 and pixel(110, 375) == locked_preset,
                    "SHOW lost the selected accent or changed a locked preset")
            app.stop()
    refused_frame_case(binary, os.environ["DISPLAY"])
    print("PASS: isolated X11/Mesa user surface, startup snapshot, malformed and live setting,"
          " unchanged locked preset, real SHOW and clean exit", flush=True)
    phone_page_case(binary, os.environ["DISPLAY"])
    input_wait_case(binary, os.environ["DISPLAY"])
    pause_case(binary, os.environ["DISPLAY"])
    controller_cases(binary, os.environ["DISPLAY"])
    lost_back_case(binary, os.environ["DISPLAY"])
    second_push_case(binary, os.environ["DISPLAY"])


def private_x11_available():
    if not all(shutil.which(tool) for tool in ("xvfb-run", "Xvfb", "xauth")):
        return False
    # Some build sandboxes prohibit *all* Unix sockets, even a private local
    # display. Don't let xvfb-run quietly select an unrelated existing server.
    try:
        with tempfile.TemporaryDirectory() as directory, socket.socket(socket.AF_UNIX) as probe:
            probe.bind(str(Path(directory) / "display"))
    except OSError as error:
        if error.errno in (errno.EACCES, errno.EPERM, errno.EAFNOSUPPORT):
            return False
        raise
    return True


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(f"Usage: {sys.argv[0]} <native locked-target executable>")
    binary = Path(sys.argv[1]).resolve()
    if len(sys.argv) == 3:
        require(sys.argv[2] == "--private-x11", "unknown lifecycle option")
        visible_case(binary)
        return
    headless_cases(binary)
    if private_x11_available():
        subprocess.run(["xvfb-run", "-a", "-s", "-screen 0 1280x480x24 -nolisten tcp",
                        sys.executable, __file__, str(binary), "--private-x11"], check=True, timeout=90)
    else:
        print("SKIP: real user-surface SHOW/live settings/BACK need Xvfb, xauth and local Unix sockets")


if __name__ == "__main__":
    main()
