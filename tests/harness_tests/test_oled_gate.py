"""Guards devicetree switches against a macro Zephyr does not generate.

Zephyr spells the per-compatible test DT_HAS_COMPAT_STATUS_OKAY(<compat>), built
on the DT_COMPAT_HAS_OKAY_<compat> macros it generates.  It does not generate
DT_HAS_<COMPAT>_ENABLED: that is an undefined identifier, so `#if` reads it as 0
and the guarded code silently compiles out.  A switch written that way fails
open -- the build passes, the symbol exists as an empty function, and nothing
happens at runtime.

This caught a real regression: a panel sleep function was empty on every board.
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ZEPHCORE = ROOT / "zephcore"

# An undefined macro used in #if is the whole bug: point at the mistake itself.
BOGUS_GATE = re.compile(r"\bDT_HAS_([A-Za-z0-9_]+?)_ENABLED\b")

def source_files():
    for path in ZEPHCORE.rglob("*"):
        if path.is_file() and path.suffix in (".c", ".h", ".cpp"):
            yield path


class OledGateTests(unittest.TestCase):
    def test_no_gate_on_a_macro_zephyr_does_not_generate(self):
        offenders = []
        for path in source_files():
            for lineno, line in enumerate(path.read_text(errors="ignore").splitlines(), 1):
                if "DT_HAS_COMPAT_STATUS_OKAY" in line or "CONFIG_DT_HAS_" in line:
                    continue
                if BOGUS_GATE.search(line):
                    offenders.append(f"{path.relative_to(ROOT)}:{lineno}: {line.strip()}")
        self.assertEqual(
            offenders,
            [],
            "DT_HAS_<COMPAT>_ENABLED is undefined, so #if reads it as 0 and the "
            "guarded code compiles out silently. Use "
            "DT_HAS_COMPAT_STATUS_OKAY(<vendor_model>):\n" + "\n".join(offenders),
        )


if __name__ == "__main__":
    unittest.main()
