#!/usr/bin/env python3
"""Build the Linux OpenCE companions the PS2 link server runs.

OpenCE hosts only accept clients of their own network version, so the link
server (tools/ps2_link_multi.py) runs one companion per version. Each is plain
upstream OpenCE at the commit tools/companion/versions.json pins, plus the
PS2 link patches in tools/companion/patches (the same series for every
version). Nothing is kept on a branch: the sources are rebuilt from the pin.

    python3 tools/build_companions.py            # every version in versions.json
    python3 tools/build_companions.py 44         # one version
    python3 tools/build_companions.py --force    # rebuild what is already built

Output: build/companion/v<N>/halo (with its libSDL3.so.0 and settings files).
The sources go in build/companion-src/v<N>; both are ignored by git.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "submodules" / "halo-ce-universal"
PATCHES = sorted((ROOT / "tools" / "companion" / "patches").glob("*.patch"))
SOURCES = ROOT / "build" / "companion-src"
OUTPUT = ROOT / "build" / "companion"
EXTRAS = ("libSDL3.so.0", "config.toml", "brokers.txt", "masters.txt")


def run(cmd: list[str], cwd: Path) -> None:
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def has_commit(sha: str) -> bool:
    return subprocess.run(["git", "cat-file", "-e", f"{sha}^{{commit}}"], cwd=ENGINE,
                          capture_output=True).returncode == 0


def stamp(entry: dict) -> str:
    names = "".join(p.name + p.read_text() for p in PATCHES)
    import hashlib
    return f"{entry['base']} {hashlib.sha256(names.encode()).hexdigest()[:16]}"


def build(entry: dict, force: bool) -> None:
    version = entry["version"]
    out = OUTPUT / f"v{version}"
    want = stamp(entry)
    if not force and (out / "halo").is_file() and (out / "stamp").read_text().strip() == want:
        print(f"v{version}: up to date")
        return
    if not has_commit(entry["base"]):
        run(["git", "fetch", "upstream", entry["base"]], ENGINE)
    src = SOURCES / f"v{version}"
    if src.exists():
        run(["git", "worktree", "remove", "--force", str(src)], ENGINE)
        shutil.rmtree(src, ignore_errors=True)
    src.parent.mkdir(parents=True, exist_ok=True)
    run(["git", "worktree", "add", "--detach", str(src), entry["base"]], ENGINE)
    run(["git", "-c", "user.name=companion-build", "-c", "user.email=build@localhost",
         "am", "--3way", *map(str, PATCHES)], src)
    run([sys.executable, "configure.py", "--release", "--lto=off", "--pgo=off", "--portable"], src)
    run(["ninja", "-j10", "linux"], src)
    out.mkdir(parents=True, exist_ok=True)
    built = src / "build" / "linux"
    for name in ("halo", *EXTRAS):
        if (built / name).exists():
            # replace, don't overwrite: a running link server may hold the old binary
            shutil.copy2(built / name, out / (name + ".new"))
            (out / (name + ".new")).replace(out / name)
    (out / "stamp").write_text(want + "\n")
    print(f"v{version}: built {out / 'halo'}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("versions", nargs="*", type=int)
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()
    entries = json.loads((ROOT / "tools" / "companion" / "versions.json").read_text())
    wanted = [e for e in entries if not args.versions or e["version"] in args.versions]
    if not wanted:
        parser.error("no such version in tools/companion/versions.json")
    for entry in wanted:
        build(entry, args.force)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
