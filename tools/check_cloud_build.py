#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Check the car programs built by GitHub before they are packaged and signed.

    python tools/check_cloud_build.py <downloaded folder> <full commit>

The folder is the run's car-programs-<commit> artifact. Its files must be the
two programs and their checksums, both must be programs for their head unit,
and GitHub's signed record must say that this repository's test workflow built
exactly these bytes from that commit on main, after every test passed. Needs
the GitHub CLI, signed in. Never asks for a signing key and changes nothing:
if it fails, sign nothing.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_package import check_program  # noqa: E402

REPO = "anonpug/MEthanol-NBT-Manager"
WORKFLOW = REPO + "/.github/workflows/test.yml"
SUMS = "SHA256SUMS.txt"
PROGRAMS = {"methanol-armle-v7": "armle-v7", "methanol-x86": "x86"}


def check_files(folder):
    """The SHA-256 of each program, after checking the folder's contents."""
    found = {path.name for path in folder.iterdir()}
    if found != {SUMS, *PROGRAMS}:
        raise ValueError(f"expected exactly {', '.join(sorted({SUMS, *PROGRAMS}))}; found {', '.join(sorted(found))}")
    listed = {}
    for line in (folder / SUMS).read_text(encoding="ascii").splitlines():
        match = re.fullmatch(r"([0-9a-f]{64})  (\S+)", line)
        if not match or match[2] in listed:
            raise ValueError(f"unreadable {SUMS}")
        listed[match[2]] = match[1]
    if listed.keys() != PROGRAMS.keys():
        raise ValueError(f"{SUMS} must list exactly the two programs")
    for name, cpu in PROGRAMS.items():
        if hashlib.sha256((folder / name).read_bytes()).hexdigest() != listed[name]:
            raise ValueError(f"{name}: the checksum does not match")
        check_program(folder / name, cpu)
    return listed


def attestation_command(program, commit):
    return ["gh", "attestation", "verify", str(program), "--repo", REPO, "--signer-workflow", WORKFLOW,
            "--source-digest", commit, "--signer-digest", commit, "--source-ref", "refs/heads/main",
            "--deny-self-hosted-runners"]


def check_origin(folder, commit, run=subprocess.run):
    for name in PROGRAMS:
        result = run(attestation_command(folder / name, commit), stdout=subprocess.PIPE,
                     stderr=subprocess.STDOUT, check=False)
        if result.returncode:
            raise ValueError(f"{name}: GitHub's record does not match this commit's build: "
                             + result.stdout.decode("utf-8", "replace").strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("commit", help="the full commit being released")
    params = parser.parse_args()
    if not re.fullmatch(r"[0-9a-f]{40}", params.commit):
        parser.error("give the full 40-character commit")
    try:
        sums = check_files(params.folder)
        check_origin(params.folder, params.commit)
    except (ValueError, OSError) as exc:
        sys.exit(f"STOP, do not sign: {exc}")
    for name, digest in sums.items():
        print(f"{digest}  {name}  ({(params.folder / name).stat().st_size:,} bytes)")
    print(f"Both programs are GitHub's own build of {params.commit}. Safe to package and sign.")


if __name__ == "__main__":
    main()
