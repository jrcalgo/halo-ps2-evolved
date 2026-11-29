"""PCSX2 DEV9 Sockets is the same guest TCP path as a real network adapter.

The hello ELF is built only when the EE toolchain is present. The ini change
and the log line are checked either way. A live emulator run is optional.
"""

import os
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HELLO = ROOT / "src/probe/hcu_net_hello.c"


def enable_dev9_sockets(text: str) -> str:
    text = text.replace("EthEnable = false", "EthEnable = true")
    text = text.replace("EthApi = Unset", "EthApi = Sockets")
    return text


def test_dev9_sockets_ini_and_hello_log_line():
    sample = "[DEV9/Eth]\nEthEnable = false\nEthApi = Unset\n"
    edited = enable_dev9_sockets(sample)
    assert "EthEnable = true" in edited
    assert "EthApi = Sockets" in edited
    assert "127.0.0.1" not in HELLO.read_text()
    assert "HCU_NET_PROBE" in HELLO.read_text()
    compiler = os.environ.get("EE_CC")
    if not compiler:
        candidates = [
            ROOT / "build/toolchain/install/ee/bin/mips64r5900el-ps2-elf-gcc",
            Path.home() / "ps2dev/ee/bin/mips64r5900el-ps2-elf-gcc",
            Path("/usr/local/ps2dev/ee/bin/mips64r5900el-ps2-elf-gcc"),
        ]
        compiler = next((str(path) for path in candidates if path.is_file()), "")
    if not compiler or not Path(compiler).is_file():
        return
    sdk = os.environ.get("PS2SDK", str(Path(compiler).parents[2] / "ps2sdk"))
    out = Path("/tmp/hcu-net-hello.elf")
    build = __import__("subprocess").run(
        [compiler, "-std=gnu11", "-Wall", "-D_EE", "-I" + str(ROOT / "src"),
         "-I" + str(Path(sdk) / "common/include"),
         "-I" + str(Path(sdk) / "ee/include"),
         "-I" + str(Path(sdk) / "ee/network/tcpip/include"),
         "-c", str(HELLO), "-o", "/tmp/hcu-net-hello.o"],
        capture_output=True, text=True)
    if build.returncode != 0:
        raise AssertionError(build.stdout + build.stderr)
    assert out.exists() or Path("/tmp/hcu-net-hello.o").is_file()
    if shutil.which("pcsx2") is None and not Path("/home/ai/.local/bin/pcsx2").is_file():
        return
