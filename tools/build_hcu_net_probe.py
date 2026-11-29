#!/usr/bin/env python3
"""Build an isolated EE network diagnostic from the pinned SDK.

hello keeps the original TCP greeting. drive runs the game's hcu_link_net
startup and speaks the directory protocol. Neither ELF is a release image.
"""
from __future__ import annotations

import argparse
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
PRELUDE = {"none": 0, "storage": 1, "audio": 2, "menu": 3}


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--host", type=ipaddress.IPv4Address, required=True)
    parser.add_argument("--port", type=int, default=16467)
    parser.add_argument("--cycles", type=int, default=20)
    parser.add_argument("--kind", choices=("hello", "drive"), default="hello")
    parser.add_argument("--prelude", choices=tuple(PRELUDE), default="none")
    parser.add_argument("--no-reset", action="store_true")
    parser.add_argument("--browser", action="store_true",
                        help="list a decoy plus one Slayer server and join the Slayer row")
    parser.add_argument("--session", action="store_true",
                        help="join a listed invite, resume after the link drops, and read the scoreboard")
    parser.add_argument("--static", nargs=3, type=ipaddress.IPv4Address,
                        metavar=("IP", "MASK", "GATEWAY"))
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or not 1 <= args.cycles <= 1000:
        parser.error("invalid port or cycle count")
    if args.kind == "drive" and args.static is not None:
        parser.error("the game stack always uses DHCP")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    install = ROOT / "build/toolchain/install"
    sdk = Path(os.environ.get("PS2SDK", install / "ps2sdk")).resolve()
    cc = Path(os.environ.get("EE_CC", install / "ee/bin/mips64r5900el-ps2-elf-gcc"))
    prelude = PRELUDE[args.prelude]
    values = {
        "HOST": str(args.host), "PORT": args.port, "CYCLES": args.cycles,
        "DHCP": int(args.static is None), "PRELUDE": prelude,
        "RESET": int(not args.no_reset), "BROWSER": int(args.browser),
        "SESSION": int(args.session), "MAP": "bloodgulch",
    }
    values.update(zip(("IP", "MASK", "GATEWAY"),
                      map(str, args.static or ("0.0.0.0",) * 3)))
    (out / "hcu_net_probe_config.h").write_text("".join(
        f"#define HCU_PROBE_{key} {json.dumps(value)}\n" for key, value in values.items()))
    common = [str(cc), "-D_EE", "-G0", "-O2", "-g", "-Wall", "-Wextra",
              "-DHCU_NET_PROBE_USE_CONFIG",
              "-I" + str(sdk / "ee/include"), "-I" + str(sdk / "common/include"),
              "-I" + str(out), "-I" + str(ROOT / "src"), "-I" + str(ROOT / "src/probe")]
    modules = {"DEV9": "ps2dev9", "NETMAN": "netman", "SMAP": "smap"}
    sources = [ROOT / "src/probe/hcu_net_hello.c"] if args.kind == "hello" else [
        ROOT / "src/probe/hcu_link_drive.c", ROOT / "src/stream/hcu_link.c",
        ROOT / "src/stream/hcu_link_net.c"]
    inputs = list(sources) + [ROOT / "src/stream/hcu_net_irx.S",
                              sdk / "ee/lib/libps2ip.a", sdk / "ee/lib/libnetman.a"]
    objects = []
    commands = []
    for source in sources:
        obj = out / (source.stem + ".o")
        objects.append(obj)
        commands.append(common + ["-c", str(source), "-o", str(obj)])
    net_defines = []
    for key, name in modules.items():
        path = sdk / f"iop/irx/{name}.irx"
        inputs.append(path)
        net_defines.append(f'-DHCU_NET_{key}_IRX="{path}"')
    irx_obj = out / "irx.o"
    objects.append(irx_obj)
    commands.append(common + net_defines + ["-c", str(ROOT / "src/stream/hcu_net_irx.S"), "-o", str(irx_obj)])
    if prelude:
        pre = {
            "IOMANX": "iomanX", "FILEXIO": "fileXio", "LIBSD": "libsd", "SDRDRV": "sdrdrv",
            "SIO2MAN": "sio2man", "PADMAN": "padman", "MCMAN": "mcman",
        }
        pre_defines = []
        for key, name in pre.items():
            path = sdk / f"iop/irx/{name}.irx"
            inputs.append(path)
            pre_defines.append(f'-DHCU_PRE_{key}_IRX="{path}"')
        pre_obj = out / "prelude.o"
        asm_obj = out / "prelude_irx.o"
        objects.extend((pre_obj, asm_obj))
        inputs.extend([ROOT / "src/probe/hcu_net_prelude.c", ROOT / "src/probe/hcu_net_prelude.S"])
        commands.append(common + ["-c", str(ROOT / "src/probe/hcu_net_prelude.c"), "-o", str(pre_obj)])
        commands.append(common + pre_defines + ["-c", str(ROOT / "src/probe/hcu_net_prelude.S"),
                                                "-o", str(asm_obj)])
    elf = out / "hcu-net-probe.elf"
    commands.append(common + ["-T" + str(sdk / "ee/startup/linkfile"),
        "-L" + str(sdk / "ee/lib"), "-Wl,-zmax-page-size=128",
        "-Wl,-Map," + str(out / "probe.map"), *[str(obj) for obj in objects],
        "-lps2ip", "-lnetman", "-lpatches", "-o", str(elf)])
    with (out / "build.log").open("w") as log:
        for command in commands:
            subprocess.run(command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
    manifest = {
        "purpose": "development probe; not release acceptance",
        "kind": args.kind,
        "protocol": "h6" if args.kind == "drive" else "probe",
        "config": values,
        "sdk_revision": subprocess.check_output(
            ["git", "-C", str(ROOT / "submodules/ps2sdk"), "rev-parse", "HEAD"], text=True).strip(),
        "commands": commands,
        "inputs": [{"path": str(p), "sha256": sha(p)} for p in inputs],
        "elf": {"path": str(elf), "sha256": sha(elf)},
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(elf)


if __name__ == "__main__":
    main()
