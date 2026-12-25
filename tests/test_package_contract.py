# SPDX-License-Identifier: MPL-2.0
"""Test the package contract without an SDK, signer, network or car."""
import hashlib
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from check_package import check_declaration, check_payload, check_program, declaration, read_declaration  # noqa: E402
from check_cloud_build import attestation_command, check_files, check_origin  # noqa: E402

DECLARATION = (ROOT / "release/package.args").read_text(encoding="utf-8")


def elf(*, elf_type=3, machine=40, flags=0x05000200, offset=0x100, abi=(1, 1, 1), duplicate=False):
    """Only the prefix scanned by Manager, not a loadable test executable."""
    note = struct.pack("<III4sIII", 4, 12, 1, b"NBT\0", *abi)
    if duplicate:
        note *= 2
    header = struct.pack("<16sHHIIIIIHHHHHH", b"\x7fELF\x01\x01\x01", elf_type, machine,
                         1, 0, 52, 0, flags, 52, 32, 1, 0, 0, 0)
    segment = struct.pack("<8I", 4, offset, 0, 0, len(note), len(note), 4, 4)
    return (header + segment).ljust(offset, b"\x00") + note


class DeclarationTest(unittest.TestCase):
    def test_repository_declaration(self):
        check_declaration(DECLARATION)
        check_declaration(DECLARATION + "\n# Info: Café\n--text=\n--property\nLicense|MPL-2.0\n")

    def test_branding_is_declared_exactly(self):
        """Review gate 6: the catalog packages from this file alone."""
        args = declaration(DECLARATION)
        self.assertEqual((args["icon"], args["name"]), (["release/icon.png"], ["MEthanol"]))
        self.assertTrue((ROOT / "release/icon.png").is_file())
        for old, new in (("--name\nMEthanol\n", "--name\nMethanol\n"), ("--name\nMEthanol\n", ""),
                         ("--icon\nrelease/icon.png\n", "--icon\n/tmp/other.png\n"),
                         ("--icon\nrelease/icon.png\n", "")):
            with self.subTest(new=new), self.assertRaises(ValueError):
                check_declaration(DECLARATION.replace(old, new))
        with self.assertRaises(ValueError):
            check_declaration(DECLARATION + "--name\nMEthanol\n")  # once only

    def test_release_accent_options_match_target_palette(self):
        theme = (ROOT / "src/theme.hpp").read_text(encoding="utf-8")
        palette = re.search(r"static const Accent palette\[\] = \{(.*?)\};", theme, re.S)
        self.assertIsNotNone(palette)
        choices = re.findall(r'\{\s*"([a-z0-9_-]+)",\s*"[^"]+",\s*(DefaultAccent|0x[0-9a-f]+)\s*\}',
                             palette[1])
        self.assertTrue(choices)
        self.assertEqual(choices[0], ("orange", "DefaultAccent"))
        accent, = (setting.split("|") for setting in declaration(DECLARATION)["setting"]
                   if setting.startswith("accent|"))
        self.assertEqual(accent[2], choices[0][0])
        self.assertEqual(accent[3].split(","), [name for name, _ in choices])

    def test_bridge_must_not_request_new_permissions(self):
        for change in (
            ("\nshow,controller\n", "\nshow,controller,runner\n"),
            ("\nshow,controller\n", "\nshow\n"),
            ("\nshow,controller\n", "\nshow,controller,diag\n"),
            ("\nshow,controller\n", "\nshow,controller,show\n"),
            ("status,live-settings,car-data,diag,companion,number-keys", "status,live-settings,car-data"),
            ("status,live-settings,car-data,diag,companion,number-keys", "status,live-settings,car-data,diag,companion"),
            ("status,live-settings,car-data,diag,companion,number-keys", "status,live-settings,car-data,diag,companion,number-keys,runner"),
            ("status,live-settings,car-data,diag,companion,number-keys", "status,live-settings,car-data,diag,companion,number-keys,net"),
            ("status,live-settings,car-data,diag,companion,number-keys", "status"),
            ("\n12:read+mhd-monitor\n", "\n12:mhd-monitor\n"),
            ("\n12:read+mhd-monitor\n", "\n12:read+mhd-monitor+clear\n"),
            ("\n12:read+mhd-monitor\n", "\n12:read+mhd-monitor,18:read\n"),
            ("--bridge-diag\n12:read+mhd-monitor\n", ""),
            ("\nsensors.fuel\n", "\nsensors.fuel,sensors.other\n"),
            ("\nsensors.fuel\n", "\nsensors.other\n"),
            ("--bridge-cds\nsensors.fuel\n", ""),
            ("\n1.24\n", "\n1.7\n"),
            ("\n1.24\n", "\n1.23\n"),  # mhd-monitor is new in 1.24
            ("\nnbt_6.5_armv7\n", "\nqnx6.5-armv7le\n"),
        ):
            old, new = change
            with self.subTest(change=change), self.assertRaises(ValueError):
                check_declaration(DECLARATION.replace(old, new))

    def test_release_options_must_be_explicit_and_safe(self):
        for trailer in ("--key\nsecret.pem\n", "--bridge-cds\nexample.field\n",
                        "--bridge-net=tcp:1234\n", "--name\nUnknown content\n",
                        "--bridge=1.7\n", "--compress\nnone\n", "@other.args\n",
                        "--set\nabc\n", "--text\n--app\n"):
            with self.subTest(trailer=trailer), self.assertRaises(ValueError):
                check_declaration(DECLARATION + trailer)

    def test_bad_settings_are_rejected(self):
        orange = "accent|Accent color|orange|orange,blue,green,ultraviolet,red,yellow"
        for setting in (
            "accent|Accent color|blue|orange,blue,green,ultraviolet,red,yellow",
            "accent|Accent color|orange|blue,green,ultraviolet,red,yellow",
            "accent|Accent color|orange|orange,blue,blue,ultraviolet,red,yellow",
            "accent|Accent color|orange|orange,blue,green,ultraviolet,red,purple",
            "accent|Accent color|orange|orange,blue,green,ultraviolet,red,yellow,gray",
            "accent| Accent color|orange|orange,blue,green,ultraviolet,red,yellow",
        ):
            with self.subTest(setting=setting), self.assertRaisesRegex(ValueError, "setting"):
                check_declaration(DECLARATION.replace(orange, setting))
        with self.assertRaisesRegex(ValueError, "setting"):
            check_declaration(DECLARATION + f"--setting\n{orange}\n")
        with self.assertRaisesRegex(ValueError, "setting"):
            check_declaration(DECLARATION.replace(f"--setting\n{orange}\n", ""))

    def test_display_limits_and_combined_wire_budget(self):
        for trailer, message in (
            ("--property\nOne|a|b\n", "property"),
            ("--text=" + "x" * 121 + "\n", "text lines"),
            ("--text=non-ASCII: é\n", "text lines"),
            (("--text=" + "x" * 120 + "\n") * 9, "2048-byte manifest"),
        ):
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                check_declaration(DECLARATION + trailer)

    def test_declaration_file_limits(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "package.args"
            path.write_bytes(b"#" * 8193)
            with self.assertRaisesRegex(ValueError, "8 KiB"):
                read_declaration(path)


class PayloadTest(unittest.TestCase):
    def payload(self, data):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "methanol.so"
            path.write_bytes(data)
            check_payload(path)

    def test_accept_arm_module_abi_1_1(self):
        self.payload(elf())
        self.payload(elf(offset=65536 - 28))  # final byte of Manager's read window

    def test_module_must_fit_the_manager_limit(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "oversize.so"
            with path.open("wb") as f:
                f.write(elf())
                f.seek(64 * 1024 * 1024)
                f.write(b"\x00")
            with self.assertRaisesRegex(ValueError, "64 MiB"):
                check_payload(path)

    def test_reject_wrong_payload_or_note(self):
        for data in (
            b"", b"x" * 128, elf(elf_type=2), elf(machine=62), elf(flags=0x05000400),
            elf(abi=(1, 1, 2)), elf(abi=(1, 2, 1)), elf(abi=(2, 1, 1)),
            elf(duplicate=True), elf()[:-1], elf(offset=65536 - 27),
            elf().replace(b"NBT\0", b"GNU\0"), elf()[:52],
        ):
            with self.subTest(size=len(data), tail=data[-12:].hex()), self.assertRaises(ValueError):
                self.payload(data)


CAR_LIBRARIES = ("libscreen.so.1", "libEGL.so.1", "libGLESv2.so.1", "libsocket.so.3", "libm.so.2", "libc.so.3")


X86_LIBRARIES = ("libsocket.so.3", "libm.so.2", "libc.so.3")


def native_elf(loader=b"/usr/lib/ldqnx.so.2", needed=CAR_LIBRARIES, flags=0x05000200, load=True,
               elf_type=2, note=False, machine=40, hash_table=False, export=b"kdMain", defined=True):
    """A minimal native QNX executable: one segment, loader, dynamic table."""
    base, phnum = 0x100000, 3 + note
    interp_at = 52 + 32 * phnum
    interp = loader + b"\0"
    names, index = b"\0", []
    for lib in needed:
        index.append(len(names)); names += lib.encode() + b"\0"
    export_at = len(names); names += export + b"\0"
    strtab_at = interp_at + len(interp)
    note_at = strtab_at + len(names)
    note_bytes = struct.pack("<III", 4, 12, 1) + b"NBT\0" + struct.pack("<III", 1, 1, 1) if note else b""
    # The export's symbol after the null one, and the hash table naming two symbols.
    sym_at = (note_at + len(note_bytes) + 3) & ~3
    symbols = bytes(16) + struct.pack("<IIIBBH", export_at, base, 1, 0x12, 0, 1 if defined else 0)
    hash_at = sym_at + len(symbols)
    hashes = struct.pack("<5I", 1, 2, 1, 0, 0)
    dyn_at = hash_at + len(hashes)
    dyn = b"".join(struct.pack("<iI", 1, i) for i in index)
    if hash_table:
        dyn += struct.pack("<iIiI", 4, base + hash_at, 6, base + sym_at)  # DT_HASH, DT_SYMTAB
    dyn += struct.pack("<iIiIiI", 5, base + strtab_at, 10, len(names), 0, 0)
    size = dyn_at + len(dyn)
    head = struct.pack("<16sHHIIIIIHHHHHH", b"\x7fELF\x01\x01\x01" + bytes(9), elf_type, machine, 1, base, 52, 0,
                       flags, 52, 32, phnum, 40, 0, 0)
    phdrs = struct.pack("<8I", 1 if load else 6, 0, base, base, size, size, 5, 0x1000)
    phdrs += struct.pack("<8I", 3, interp_at, base + interp_at, base + interp_at, len(interp), len(interp), 4, 1)
    phdrs += struct.pack("<8I", 2, dyn_at, base + dyn_at, base + dyn_at, len(dyn), len(dyn), 6, 4)
    if note:
        phdrs += struct.pack("<8I", 4, note_at, base + note_at, base + note_at, len(note_bytes), len(note_bytes), 4, 4)
    body = head + phdrs + interp + names + note_bytes
    return body + bytes(sym_at - len(body)) + symbols + hashes + dyn


class NativeProgramTest(unittest.TestCase):
    """The vehicle payload: an ARM executable without the module note."""
    def program(self, data, cpu="armle-v7"):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "methanol"
            path.write_bytes(data)
            check_program(path, cpu)

    def test_accept_native_executable(self):
        self.program(native_elf())
        self.program(native_elf(needed=("libc.so.3",)))
        # The note's name as ordinary text (a string, not a PT_NOTE) is not a module note.
        self.program(native_elf() + b"NBT\0 plain text, not a note")

    def test_reject_module_or_other_files(self):
        for data in (b"", b"x" * 128, elf(elf_type=2), elf(),
                     elf(elf_type=3).replace(b"NBT\0", b"GNU\0"),
                     elf(elf_type=2, machine=62).replace(b"NBT\0", b"GNU\0"),
                     # Loads but would not run on the car: header-only checks accepted these.
                     elf(elf_type=2).replace(b"NBT\0", b"GNU\0"),
                     native_elf(loader=b"/lib/ld-linux.so.3"), native_elf(needed=CAR_LIBRARIES + ("libstdc++.so.6",)),
                     native_elf(needed=()), native_elf(flags=0x05000400), native_elf(load=False),
                     native_elf(elf_type=3), native_elf(note=True), native_elf()[:-8]):
            with self.subTest(size=len(data)), self.assertRaises(ValueError):
                self.program(data)


    def test_accept_original_nbt_program(self):
        """The original NBT's program: Intel 386, only libc, libm and libsocket, DT_HASH."""
        x86 = dict(machine=3, flags=0, needed=X86_LIBRARIES, hash_table=True)
        self.program(native_elf(**x86), "x86")
        self.program(native_elf(**dict(x86, needed=("libc.so.3",))), "x86")
        self.program(native_elf(hash_table=True), "armle-v7")  # ARM may carry DT_HASH too

    def test_reject_wrong_cpu_or_original_nbt_imports(self):
        x86 = dict(machine=3, flags=0, needed=X86_LIBRARIES, hash_table=True)
        for data, cpu in (
            (native_elf(), "x86"),                          # an ARM program labelled x86
            (native_elf(**x86), "armle-v7"),                # an x86 program labelled ARM
            (native_elf(**x86), None),                      # ... and by default
            (native_elf(**dict(x86, needed=CAR_LIBRARIES)), "x86"),       # libraries it does not have
            (native_elf(**dict(x86, needed=X86_LIBRARIES + ("libscreen.so.1",))), "x86"),
            (native_elf(**dict(x86, needed=X86_LIBRARIES + ("libGLESv2.so.1",))), "x86"),
            (native_elf(**dict(x86, hash_table=False)), "x86"),          # no table its loader reads
            (native_elf(**dict(x86, export=b"other")), "x86"),           # no kdMain for libKD
            (native_elf(**dict(x86, defined=False)), "x86"),             # ... only a reference to one
            (native_elf(**dict(x86, flags=0x05000200)), "x86"),          # ARM ABI flags
            (native_elf(**dict(x86, machine=62)), "x86"),                # x86-64
            (native_elf(**dict(x86, note=True)), "x86"),                 # a module, not a program
            (native_elf(**dict(x86, loader=b"/lib/ld-linux.so.2")), "x86"),
        ):
            with self.subTest(cpu=cpu, size=len(data)), self.assertRaises(ValueError):
                self.program(data) if cpu is None else self.program(data, cpu)


class CloudBuildTest(unittest.TestCase):
    """What the signing PC checks before it signs programs GitHub built."""
    COMMIT = "a" * 40

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name)
        self.write("methanol-armle-v7", native_elf())
        self.write("methanol-x86", native_elf(machine=3, flags=0, needed=X86_LIBRARIES, hash_table=True))
        self.sums()

    def write(self, name, data):
        (self.folder / name).write_bytes(data)

    def sums(self):
        self.write("SHA256SUMS.txt", b"".join(
            f"{hashlib.sha256((self.folder / name).read_bytes()).hexdigest()}  {name}\n".encode()
            for name in ("methanol-armle-v7", "methanol-x86")))

    def test_accepts_the_two_programs(self):
        self.assertEqual(set(check_files(self.folder)), {"methanol-armle-v7", "methanol-x86"})

    def test_rejects_a_changed_program(self):
        self.write("methanol-x86", (self.folder / "methanol-x86").read_bytes() + b"x")
        with self.assertRaisesRegex(ValueError, "checksum"):
            check_files(self.folder)

    def test_rejects_swapped_programs_with_valid_checksums(self):
        evo, x86 = ((self.folder / name).read_bytes() for name in ("methanol-armle-v7", "methanol-x86"))
        self.write("methanol-armle-v7", x86)
        self.write("methanol-x86", evo)
        self.sums()
        with self.assertRaises(ValueError):
            check_files(self.folder)

    def test_rejects_missing_extra_or_unlisted_files(self):
        self.write("other", b"")
        with self.assertRaises(ValueError):
            check_files(self.folder)
        (self.folder / "other").unlink()
        sums = (self.folder / "SHA256SUMS.txt").read_bytes()
        for bad in (sums.splitlines(True)[0], sums + sums, b"", sums.replace(b"  ", b" ")):
            with self.subTest(bad=bad):
                self.write("SHA256SUMS.txt", bad)
                with self.assertRaises(ValueError):
                    check_files(self.folder)
        self.write("SHA256SUMS.txt", sums)
        (self.folder / "methanol-x86").unlink()
        with self.assertRaises(ValueError):
            check_files(self.folder)

    def test_origin_is_pinned_and_a_refusal_stops(self):
        command = attestation_command("program", self.COMMIT)
        for flag, value in (("--repo", "anonpug/MEthanol-NBT-Manager"), ("--source-digest", self.COMMIT),
                            ("--source-ref", "refs/heads/main"),
                            ("--signer-workflow", "anonpug/MEthanol-NBT-Manager/.github/workflows/test.yml")):
            self.assertEqual(command[command.index(flag) + 1], value)
        self.assertTrue((ROOT / ".github/workflows/test.yml").is_file())

        def answer(code):
            return lambda *_, **__: type("Result", (), {"returncode": code, "stdout": b"no match"})()
        check_origin(self.folder, self.COMMIT, answer(0))
        with self.assertRaisesRegex(ValueError, "no match"):
            check_origin(self.folder, self.COMMIT, answer(1))


if __name__ == "__main__":
    unittest.main()
