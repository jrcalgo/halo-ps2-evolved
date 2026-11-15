"""The hand-written no-MCC stubs in tools/hcu_ps2_link.py must take the same parameters as the desktop
port functions they stand in for.

Upstream gave mcc_particle_system_markers a sixth parameter (the marker slot count) ahead of the world marker
count. The stub kept five, named the fifth world_count, and so returned the slot count: every particle system
attached to a marker (the rocket's flight trail) then emitted from marker slots that had never been filled, and the
first rocket fired on Blood Gulch halted the game on assert_valid_real_point3d(0, nan, nan)."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINK = ROOT / "tools/hcu_ps2_link.py"
PORT = ROOT / "submodules/halo-ce-universal/port/linux/game"


def parameter_count(parameters: str) -> int:
    parameters = " ".join(parameters.split())
    return 0 if parameters in ("", "void") else parameters.count(",") + 1


def stub_signatures() -> dict[str, int]:
    text = LINK.read_text()
    found = {}
    for name, body in re.findall(r'^\s+"(\w+)":\s*(?:\(\s*)?"((?:[^"\\]|\\.)*)"', text, re.M):
        match = re.search(r"\b" + name + r"\(([^)]*)\)", body)
        if match:
            found[name] = parameter_count(match.group(1))
    return found


def real_signatures() -> dict[str, int]:
    found = {}
    for path in PORT.glob("*.c"):
        text = path.read_text(errors="ignore")
        for match in re.finditer(r"^[\w][^;{}()\n]*?\b(\w+)\(([^)]*)\)\s*\n?\{", text, re.M):
            found.setdefault(match.group(1), parameter_count(match.group(2)))
    return found


class Ps2LinkStubSignatures(unittest.TestCase):
    def test_stub_parameter_counts_match_the_port_functions(self) -> None:
        if not PORT.is_dir():
            self.skipTest("submodule not checked out")
        stubs, real = stub_signatures(), real_signatures()
        self.assertIn("mcc_particle_system_markers", stubs)
        wrong = {name: (count, real[name]) for name, count in stubs.items() if name in real and real[name] != count}
        self.assertEqual(wrong, {}, "stub parameters differ from the port function (stub, real)")

    def test_marker_stub_returns_the_world_marker_count(self) -> None:
        text = LINK.read_text()
        match = re.search(r'"mcc_particle_system_markers": "([^"]*)"', text)
        self.assertIsNotNone(match)
        self.assertIn("short maximum, short world_count", match.group(1))
        self.assertIn("return world_count;", match.group(1))


if __name__ == "__main__":
    unittest.main()
