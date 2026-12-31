#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Check MEthanol's ARM payload and unsigned NBT Manager declaration.

This is deliberately not a general-purpose packager. No signature, permission,
or artifact is produced. See NBTFoundry/manager v0.32.4 tools/package.py and
docs/app-bridge.md; the pinned SDK separately checks the linked module.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import re
import struct
import sys

# car-data is optional and limited to the fuel level (iDrive sensors.fuel);
# diag is optional and limited to reading the engine: MHD's monitor block
# (2C 88 01) and, without MHD, the engine's own ethanol value (class read).
# companion is optional: the read-only page in the phone app.
# number-keys is optional: the number keys stay iDrive's favourites.
# The vehicle payload is a native QNX program, so no runner.
EXPECTED = {"app": "methanol", "compat": "nbt_6.5_armv7", "bridge": "1.24", "bridge-cds": "sensors.fuel",
            "bridge-diag": "12:read+mhd-monitor",
            # The approved branding, so a package built from this file alone (the
            # catalog's @release/package.args) carries the icon and name too.
            "icon": "release/icon.png", "name": "MEthanol"}
CAPS = {"bridge-uses": ("show", "controller"),
        "bridge-optional": ("status", "live-settings", "car-data", "diag", "companion", "number-keys")}
SETTINGS = {"accent": ("orange", ("orange", "blue", "green", "ultraviolet", "red", "yellow")),
            "debug_log": ("off", ("off", "on"))}
REPEATED = {"setting", "property", "text"}
ALLOWED = EXPECTED.keys() | CAPS.keys() | REPEATED
SETTING_KEY = re.compile(r"[a-z][a-z0-9_]{0,15}")
SETTING_CHOICE = re.compile(r"[a-z0-9_-]{1,12}")
LABEL = re.compile(r"[ -{}~]{1,24}")  # printable ASCII other than the separator
VALUE = re.compile(r"[ -{}~]{1,64}")
TEXT = re.compile(r"[ -~]{0,120}")
MAX_ARGS = 8192
MAX_MANIFEST = 2048
MAX_PAYLOAD = 64 * 1024 * 1024
NOTE_READ = 65536
ELF_HEADER = struct.Struct("<16sHHIIIIIHHHHHH")
PROGRAM_HEADER = struct.Struct("<8I")
NOTE_HEADER = struct.Struct("<III")
MODULE_ABI = (1, 1, 1)  # ABI major, minor, module (not guest).
QNX_LOADER = b"/usr/lib/ldqnx.so.2"
# The head unit's own libraries a native program may import (screen, GLES 2
# and its EGL, sockets for NBT Manager's channels, maths, C).
NATIVE_LIBRARIES = {"libscreen.so.1", "libEGL.so.1", "libGLESv2.so.1", "libsocket.so.3", "libm.so.2", "libc.so.3"}
# The original NBT (x86) has no libscreen.so.1 or libGLESv2.so.1 on its
# loader's path and opens its own graphics libraries at run time: its program
# imports only the C library, maths and sockets (the SDK's libnbt-gl-none answers the OpenGL calls).
X86_LIBRARIES = {"libsocket.so.3", "libm.so.2", "libc.so.3"}
# Per QNX_CPU: ELF machine (EM_ARM, EM_386) and what each build's program may import.
CPUS = {"armle-v7": (40, NATIVE_LIBRARIES), "x86": (3, X86_LIBRARIES)}


def read_declaration(path):
    if not path.is_file():
        raise ValueError("release declaration must be a regular file")
    with path.open("rb") as source:
        contents = source.read(MAX_ARGS + 1)
    if len(contents) > MAX_ARGS:
        raise ValueError("release declaration exceeds 8 KiB")
    return contents.decode("utf-8")


def declaration(source):
    """Parse the template's one-argument-per-line @file format, narrowly."""
    entries = iter((n, line) for n, line in enumerate(source.splitlines(), 1)
                   if line.strip() and not line.lstrip().startswith("#"))
    args = defaultdict(list)
    for n, line in entries:
        flag, equals, value = line.partition("=")
        if not flag.startswith("--") or flag[2:] not in ALLOWED:
            # Don't echo an unreviewed argument/value (it could be a secret).
            raise ValueError(f"line {n}: option is not allowed in this development declaration")
        key = flag[2:]
        if key not in REPEATED and key in args:
            raise ValueError(f"line {n}: duplicate --{key}")
        if not equals:
            value = next(entries, (n, ""))[1]
            if not value or value.startswith(("-", "@")):
                raise ValueError(f"line {n}: missing value for --{key}; use --{key}= for an empty value")
        args[key].append(value)
    return args


def check_declaration(source):
    args = declaration(source)
    for key, want in EXPECTED.items():
        if args.get(key) != [want]:
            raise ValueError(f"--{key} must be {want}")
    for key, want in CAPS.items():
        caps = args.get(key, [""])[0].split(",")
        if len(caps) != len(want) or set(caps) != set(want):
            raise ValueError(f"--{key} must contain exactly {','.join(want)}; no extra permissions")

    seen = set()
    for setting in args["setting"]:
        parts = setting.split("|")
        if len(parts) != 4:
            raise ValueError("settings require key|label|default|choices")
        key, label, default, choice_list = parts
        choices = tuple(choice_list.split(","))
        if (not SETTING_KEY.fullmatch(key) or key in seen or not LABEL.fullmatch(label)
                or label != label.strip() or not 1 <= len(choices) <= 6
                or len(set(choices)) != len(choices)
                or not all(SETTING_CHOICE.fullmatch(c) for c in choices) or default not in choices):
            raise ValueError("invalid setting key, label, default, or choices; no duplicate keys or choices")
        if SETTINGS.get(key) != (default, choices):
            raise ValueError(f"unexpected development setting contract for {key}")
        seen.add(key)
    if seen != SETTINGS.keys():
        raise ValueError("declare exactly the accent and debug_log settings")

    props = args["property"]
    if len(props) > 8:
        raise ValueError("Manager allows at most eight properties")
    for prop in props:
        label, _, value = prop.partition("|")
        if (not LABEL.fullmatch(label) or not VALUE.fullmatch(value)
                or label != label.strip() or value != value.strip()):
            raise ValueError("invalid property; expected label|value within Manager's limits")
    text = args["text"]
    if len(text) > 20 or not all(TEXT.fullmatch(line) for line in text):
        raise ValueError("Manager allows at most 20 text lines of up to 120 printable ASCII characters")

    # Reserve the maximum length of the fields Manager's packager generates
    # (v0.46.0 tools/package.py) for a zstd-compressed executable with the
    # icon and name assets the release adds. No key, actual version, hash,
    # compression or output is needed here.
    records = ["package=" + "0" * 32, "version=" + "0" * 48, "sequence=" + str(2**64 - 1),
               "platform=qnx6.5-armv7le", f"size={MAX_PAYLOAD}", "sha256=" + "0" * 64,
               f"stored_size={MAX_PAYLOAD}", "stored_sha256=" + "0" * 64,
               f"executable_stored={MAX_PAYLOAD}", f"assets_size={MAX_PAYLOAD}", "assets_sha256=" + "0" * 64]
    for field, values in args.items():
        records.extend(f"{field}={v}" for v in values)
    if sum(len(record) + 1 for record in records) > MAX_MANIFEST:
        raise ValueError("declaration could exceed Manager's 2048-byte manifest budget")


def check_abi(prefix):
    """Require the module note where Manager's packager will actually see it."""
    if len(prefix) < ELF_HEADER.size:
        raise ValueError("expected a little-endian ELF32 ARM module (ET_DYN)")
    ident, elf_type, machine, version, _, phoff, _, flags, _, phsize, phnum, *_ = ELF_HEADER.unpack_from(prefix)
    if (ident[:7] != b"\x7fELF\x01\x01\x01" or elf_type != 3 or machine != 40 or version != 1
            or flags >> 24 != 5 or flags & 0x400):
        raise ValueError("expected a little-endian ELF32 ARM EABI5 module (ET_DYN, not hard-float)")
    if (phoff < ELF_HEADER.size or phsize < PROGRAM_HEADER.size or not 1 <= phnum <= 64
            or phoff + phsize * phnum > len(prefix)):
        raise ValueError("unreadable ELF program header table in Manager's first 64 KiB")

    notes = []
    for i in range(phnum):
        kind, off, _, _, size, *_ = PROGRAM_HEADER.unpack_from(prefix, phoff + phsize * i)
        end = off + size
        if kind != 4 or end > len(prefix):  # PT_NOTE; same read window as Manager.
            continue
        while off + NOTE_HEADER.size <= end:
            namesz, descsz, kind = NOTE_HEADER.unpack_from(prefix, off)
            name = off + NOTE_HEADER.size
            desc = name + ((namesz + 3) & ~3)
            off = desc + ((descsz + 3) & ~3)
            if namesz > 64 or descsz > 1024 or off > end:
                break
            if namesz == 4 and prefix[name:name + 4] == b"NBT\0" and kind == 1 and descsz >= 12:
                notes.append(struct.unpack_from("<III", prefix, desc))
    if notes != [MODULE_ABI]:
        raise ValueError("expected one NBT module ABI 1.1 note in Manager's first 64 KiB")


def check_native(data, cpu="armle-v7"):
    """A native QNX 6.5 program for the head unit's CPU: an ARM EABI5
    soft-float executable (the NBT Evo) or an Intel 386 one (the original NBT),
    with no module note, so Manager runs it itself instead of handing it to
    nbt-runner. It must name the QNX loader, load from its segments, and import
    only that unit's own libraries; on x86 it also carries DT_HASH, the only
    symbol table the original NBT's loader is known to read."""
    machine_wanted, libraries = CPUS[cpu]
    if len(data) < ELF_HEADER.size:
        raise ValueError("not an ELF executable")
    ident, elf_type, machine, version, _, phoff, _, flags, _, phsize, phnum, *_ = ELF_HEADER.unpack_from(data)
    if ident[:7] != b"\x7fELF\x01\x01\x01" or elf_type != 2 or machine != machine_wanted or version != 1:
        raise ValueError("expected a 32-bit little-endian " + ("Intel 386" if cpu == "x86" else "ARM") + " executable")
    if cpu == "x86" and flags:
        raise ValueError("unexpected ELF flags for an Intel 386 program")
    if cpu != "x86" and (flags >> 24 != 5 or flags & 0x400):
        raise ValueError("expected the ARM EABI5 soft-float ABI")
    if (phoff < ELF_HEADER.size or phsize < PROGRAM_HEADER.size or not 1 <= phnum <= 64
            or phoff + phsize * phnum > len(data)):
        raise ValueError("unreadable ELF program header table")
    headers = [PROGRAM_HEADER.unpack_from(data, phoff + phsize * i) for i in range(phnum)]
    # The module note as Manager finds it: an "NBT" note in a PT_NOTE segment
    # within its first 64 KiB. The same bytes as ordinary text don't count.
    prefix = data[:NOTE_READ]
    for kind, off, _, _, size, *_ in headers:
        end = off + size
        if kind != 4 or end > len(prefix):
            continue
        while off + NOTE_HEADER.size <= end:
            namesz, descsz, _ = NOTE_HEADER.unpack_from(prefix, off)
            name = off + NOTE_HEADER.size
            if namesz == 4 and prefix[name:name + 4] == b"NBT\0":
                raise ValueError("a native program must not carry the NBT module note")
            off = name + ((namesz + 3) & ~3) + ((descsz + 3) & ~3)
            if namesz > 64 or descsz > 1024 or off > end:
                break
    loads = [h for h in headers if h[0] == 1]  # PT_LOAD: type, offset, vaddr, paddr, filesz, memsz
    if not loads or any(h[1] + h[4] > len(data) or h[4] > h[5] for h in loads):
        raise ValueError("expected loadable segments inside the file")

    def at(vaddr, size):  # a virtual address in a loaded segment, as a file offset
        for _, off, va, _, filesz, *_ in loads:
            if va <= vaddr and vaddr + size <= va + filesz:
                return off + vaddr - va
        raise ValueError("dynamic table points outside the loaded segments")

    interp = [h for h in headers if h[0] == 3]  # PT_INTERP
    if len(interp) != 1 or data[interp[0][1]:interp[0][1] + interp[0][4]] != QNX_LOADER + b"\0":
        raise ValueError("expected the QNX 6.5 loader " + QNX_LOADER.decode())
    dynamic = [h for h in headers if h[0] == 2]  # PT_DYNAMIC
    if len(dynamic) != 1 or dynamic[0][1] + dynamic[0][4] > len(data):
        raise ValueError("expected one dynamic table")
    entries = [struct.unpack_from("<iI", data, dynamic[0][1] + 8 * i) for i in range(dynamic[0][4] // 8)]
    strtab = [v for t, v in entries if t == 5]  # DT_STRTAB
    strsz = [v for t, v in entries if t == 10]  # DT_STRSZ
    if len(strtab) != 1 or len(strsz) != 1:
        raise ValueError("dynamic table without its string table")
    names = data[at(strtab[0], strsz[0]):][:strsz[0]]
    needed = set()
    for t, v in entries:
        if t == 0:  # DT_NULL
            break
        if t == 1:  # DT_NEEDED
            if v >= len(names):
                raise ValueError("unreadable imported library name")
            needed.add(names[v:names.index(b"\0", v)].decode("ascii", "replace"))
    if not needed or not needed <= libraries:
        raise ValueError("imports libraries the car may not have: " + ", ".join(sorted(needed - libraries))
                         if needed else "imports no libraries")
    tables = [v for t, v in entries if t == 4]  # DT_HASH
    if cpu == "x86" and not tables:
        raise ValueError("expected a DT_HASH symbol table for the original NBT's loader")
    if cpu == "x86":  # libKD, opened at run time, refers to the program's kdMain
        symtab = [v for t, v in entries if t == 6]  # DT_SYMTAB
        if len(symtab) != 1:
            raise ValueError("dynamic table without its symbol table")
        count = struct.unpack_from("<I", data, at(tables[0], 8) + 4)[0]  # nchain: the symbols
        symbols = at(symtab[0], 16 * count)
        for i in range(count):
            name, _, _, _, _, section = struct.unpack_from("<IIIBBH", data, symbols + 16 * i)
            if section and names[name:name + 7] == b"kdMain\0":
                break
        else:
            raise ValueError("expected kdMain exported for the original NBT's display library")


def check_program(path, cpu="armle-v7"):
    if not path.is_file():
        raise ValueError("program must be a regular file")
    with path.open("rb") as source:
        if source.seek(0, 2) > MAX_PAYLOAD:
            raise ValueError("executable exceeds Manager's 64 MiB limit")
        source.seek(0)
        check_native(source.read(), cpu)


def check_payload(path):
    if not path.is_file():
        raise ValueError("module must be a regular file")
    with path.open("rb") as source:
        if source.seek(0, 2) > MAX_PAYLOAD:
            raise ValueError("executable exceeds Manager's 64 MiB limit")
        source.seek(0)
        check_abi(source.read(NOTE_READ))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("payload", type=Path, help="the SDK-verified app module, or with --native the program")
    parser.add_argument("--native", action="store_true", help="check a native QNX program (the vehicle build)")
    parser.add_argument("--cpu", choices=sorted(CPUS), default="armle-v7",
                        help="with --native: the head unit's CPU, as QNX_CPU names it (x86: the original NBT)")
    parser.add_argument("--args", type=Path, default=Path("release/package.args"))
    params = parser.parse_args()
    for path, check in ((params.args, lambda path: check_declaration(read_declaration(path))),
                        (params.payload, (lambda path: check_program(path, params.cpu)) if params.native
                         else check_payload)):
        try:
            check(path)
        except (ValueError, OSError) as exc:
            sys.exit(f"Development preflight: {path}: {exc}")
    print("Development preflight passed: unsigned declaration and " +
          (f"native QNX program ({params.cpu})." if params.native else "NBT module ABI 1.1."))
    print("No package was created or signed; not an installation or vehicle check.")


if __name__ == "__main__":
    main()
