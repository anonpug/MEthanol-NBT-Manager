#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Offline input checks for make. A failed check never refreshes a cache stamp."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

SDK_COMMIT = "c3399906da518ff4d2f926921561b990761aa5e0"
TOOLCHAIN_VERSION = "nbt-toolchain 1.4.0"
LLVM_VERSION = "17.0.6"


def checked(*command):
    p = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       env=dict(os.environ, LC_ALL="C", GIT_OPTIONAL_LOCKS="0"))
    if p.returncode:
        msg = p.stderr.decode(errors="replace").strip() or "exit %s" % p.returncode
        raise ValueError("%s: %s" % (command[0], msg))
    return p.stdout.decode(errors="replace").rstrip("\n")


def file_hash(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def tool_id(command):
    # Support e.g. CC="ccache gcc"; the wrapper and compiler are both inputs.
    args = shlex.split(command)
    if not args:
        raise ValueError("empty compiler command")
    version = checked(*(args + ["--version"]))
    if not version:
        raise ValueError("%s returned no version" % command)
    files = []
    for arg in args:
        path = shutil.which(arg)
        if path and Path(path).is_file():
            path = Path(path).resolve()
            files.append((str(path), file_hash(path)))
    return command, version, files


def sdk_key(args):
    sdk = Path(args.sdk).resolve()
    def git(*cmd):
        return checked("git", "-C", str(sdk), *cmd)
    if Path(git("rev-parse", "--show-toplevel")).resolve() != sdk or git("rev-parse", "HEAD") != SDK_COMMIT:
        raise ValueError("expected NBTFoundry SDK commit " + SDK_COMMIT)
    if git("status", "--porcelain", "--untracked-files=normal", "--ignore-submodules=none"):
        raise ValueError("SDK or submodule has local changes; use a clean pinned checkout")
    # The SDK consumes its direct submodules. Nested test-framework repos
    # are not build inputs for this application.
    subs = git("submodule", "status").splitlines()
    if not subs or any(not line.startswith(" ") for line in subs):
        raise ValueError("initialize all pinned SDK submodules before building")
    # No submodule tag/branch descriptions in the key: they need not match
    # across otherwise identical checkouts.
    inputs = [str(sdk), SDK_COMMIT, [line.split()[:2] for line in subs],
              args.value, [tool_id(t) for t in args.tool]]
    if args.toolchain:
        tc = Path(args.toolchain).resolve()
        version = (tc / "VERSION").read_text().splitlines()
        if not version or version[0] != TOOLCHAIN_VERSION:
            raise ValueError("expected " + TOOLCHAIN_VERSION)
        llvm = checked(str(tc / "bin" / "clang"), "--version")
        if llvm.splitlines()[:1] != ["NBT clang version " + LLVM_VERSION]:
            raise ValueError("expected the NBT clang " + LLVM_VERSION + " toolchain")
        # VERSION identifies the release; the upstream installer checks the
        # archive SHA-256. Key the SDK build by the actual installed bytes,
        # including system headers that -MMD intentionally does not track.
        tree = hashlib.sha256()
        # clang/clang++/clang-17 and several binutils share the same bytes.
        # Hash each real file once per check, not once per alias. Still key
        # every relative path and reread the installation on every invocation.
        hashes = {}
        for path in sorted(tc.rglob("*")):
            if path.is_file():
                real = path.resolve() if path.is_symlink() else path
                if real not in hashes:
                    hashes[real] = file_hash(real)
                tree.update(str(path.relative_to(tc)).encode() + b"\x00")
                tree.update(hashes[real].encode())
        inputs.extend([str(tc), tree.hexdigest()])
    print(digest(inputs))


def stamp(args):
    key = digest([file_hash(Path(__file__)), file_hash(Path("Makefile")), args.value,
                  [tool_id(tool) for tool in args.tool],
                  {k: os.environ.get(k) for k in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH",
                                                   "LIBRARY_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX",
                                                   "SOURCE_DATE_EPOCH", "SDKROOT", "MACOSX_DEPLOYMENT_TARGET")}])
    dst = Path(args.path)
    value = key + "\n"
    if dst.is_file() and dst.read_text() == value:
        return
    dst.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=str(dst.parent), delete=False, mode="w") as f:
        f.write(value)
    try:
        os.replace(f.name, str(dst))
    finally:
        if os.path.exists(f.name):
            os.unlink(f.name)


def build_dir(args):
    # Never claim an arbitrary nonempty folder as build output. Also keep a
    # later clean from removing files someone added alongside our products.
    raw = Path(args.path)
    dst = raw.resolve()
    cwd = Path.cwd()
    if (not args.path.strip() or raw.is_symlink() or dst in (cwd, Path.home(),
            Path(tempfile.gettempdir()).resolve(), Path("/tmp")) or dst in cwd.parents or ".git" in dst.parts):
        raise ValueError("refusing unsafe build directory: " + str(dst))
    marker = dst / ".methanol-build-root"
    label = "MEthanol-NBT-Manager build directory v1\n"
    if args.action == "prepare" and marker.is_file() and not marker.is_symlink() and marker.read_text() == label:
        return
    if not dst.exists():
        if args.action == "clean":
            return
        dst.mkdir(parents=True)
    names = set(p.name for p in dst.iterdir())
    # Older Makefiles' products stay listed so their folders can still be cleaned.
    parts = ("main-mod.o mix-mod.o state-mod.o prefs-mod.o mix-test.o state-test.o ui-test.o main-host.o "
             "main-qnx.o mix-qnx.o state-qnx.o prefs-qnx.o no-gles-qnx.o main-fixture.o prefs-fixture.o "
             "test-planner test-workspace test-math-regressions test-state-regressions test-target-context "
             "test-ui test-fuel-menu test-manual-ui lifecycle-fixture methanol-host methanol.so methanol methanol.full").split()
    cfg = {".test-config", ".host-config", ".module-config", ".native-config"}
    known = set(parts) | {n + ".d" for n in parts} | {n[:-2] + ".d" for n in parts if n.endswith(".o")}
    known |= cfg | {marker.name, "methanol.so.map", "methanol.map", "methanol.full.map", "sdk"}
    if names - known or any(p.is_dir() and p.name != "sdk" for p in dst.iterdir()):
        raise ValueError("build directory contains unrelated files: " + str(dst))
    if args.action == "clean":
        if not marker.is_file() or marker.is_symlink() or marker.read_text() != label:
            raise ValueError("refusing to clean an unmarked directory: " + str(dst))
        shutil.rmtree(str(dst))
        return
    # Recognize the previous Makefile's products in the default build folder.
    # Otherwise only a new/empty directory or an actual old config stamp is accepted.
    legacy = dst == cwd / "build" and {"sdk", "methanol.so", "main-mod.o"} <= names
    has_stamp = any((dst / n).is_file() and re.fullmatch(r"[0-9a-f]{64}\n?", (dst / n).read_text())
                    for n in cfg & names)
    if marker.name in names or (names and not legacy and not has_stamp):
        raise ValueError("choose a fresh dedicated build directory, not " + str(dst))
    marker.write_text(label)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    sub = cli.add_subparsers(dest="action")
    for name in ("sdk-key", "stamp"):
        p = sub.add_parser(name)
        p.add_argument("--value", action="append", default=[])
        p.add_argument("--tool", action="append", default=[])
        if name == "sdk-key":
            p.add_argument("sdk")
            p.add_argument("--toolchain")
            p.set_defaults(run=sdk_key)
        else:
            p.add_argument("path")
            p.set_defaults(run=stamp)
    for action in ("prepare", "clean"):
        p = sub.add_parser(action)
        p.add_argument("path")
        p.set_defaults(run=build_dir)
    args = cli.parse_args()
    if not args.action:
        cli.error("choose a build input operation")
    try:
        args.run(args)
    except (OSError, ValueError) as e:
        sys.exit("build inputs: %s" % e)


if __name__ == "__main__":
    main()
