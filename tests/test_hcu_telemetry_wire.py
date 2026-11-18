"""Binary telemetry ring and datagram packer (src/stream/hcu_telemetry_wire.c), compiled for the host
with the same flags as the other host C tests."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def build(temp: Path) -> Path:
    executable = temp / "hcu-telemetry-wire-test"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I" + str(ROOT / "src"),
                    str(ROOT / "tests/hcu_telemetry_wire_main.c"), str(ROOT / "src/stream/hcu_telemetry_wire.c"),
                    "-o", str(executable)], cwd=ROOT, check=True, capture_output=True, text=True)
    return executable


def test_ring_and_packer_host():
    with tempfile.TemporaryDirectory(prefix="telemetry-wire-") as temp:
        result = subprocess.run([str(build(Path(temp)))], capture_output=True, text=True)
        assert result.returncode == 0, result.stderr


def test_wire_header_has_no_ps2_dependencies():
    for name in ("hcu_telemetry_wire.h", "hcu_telemetry_wire.c"):
        text = (ROOT / "src/stream" / name).read_text()
        for header in ("kernel.h", "ps2ip.h", "tamtypes.h", "libmc.h"):
            assert header not in text, (name, header)
