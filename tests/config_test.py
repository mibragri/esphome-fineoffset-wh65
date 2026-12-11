#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Configuration checks: example.yaml validates, and settings the receiver cannot
work with are rejected at build time instead of failing silently on air.

Each case changes one line of example.yaml and runs `esphome config`.
Needs `esphome` on PATH (or ESPHOME=/path/to/esphome) and a secrets.yaml next to
example.yaml (CI writes placeholders).
"""

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ESPHOME = os.environ.get("ESPHOME", "esphome")

# (name, old line, new line, text the error must contain; None = must pass)
CASES = [
    ("example as is", None, None, None),
    ("crc on", "  crc_enable: false", "  crc_enable: true", "crc_enable"),
    ("whitening on", "  whitening: false", "  whitening: true", "whitening"),
    ("wrong length", "  packet_length: 17", "  packet_length: 20", "packet_length"),
    ("wrong sync", "  sync1: 0x2D", "  sync1: 0xD3", "sync1"),
    ("loose sync", "  sync_mode: 16/16", "  sync_mode: 15/16", "sync_mode"),
    ("OOK", "  modulation_type: 2-FSK", "  modulation_type: ASK/OOK", "modulation_type"),
    ("timeout too short", "  cc1101_id: radio", "  cc1101_id: radio\n  timeout: 30s", "timeout"),
    ("timeout at minimum", "  cc1101_id: radio", "  cc1101_id: radio\n  timeout: 60s", None),
    ("timeout too long", "  cc1101_id: radio", "  cc1101_id: radio\n  timeout: 2d", "timeout"),
    ("no packet mode", "  packet_mode: true", "  packet_mode: false", "packet_mode"),
    ("wrong sync0", "  sync0: 0xD4", "  sync0: 0x91", "sync0"),
    ("manchester on", "  whitening: false", "  whitening: false\n  manchester: true", "manchester"),
    ("GFSK accepted", "  modulation_type: 2-FSK", "  modulation_type: GFSK", None),
]


def run_case(name, old, new, must_contain):
    text = (ROOT / "example.yaml").read_text(encoding="utf-8")
    if old is not None:
        if text.count(old) != 1:
            return f"{name}: line {old!r} not found exactly once in example.yaml"
        text = text.replace(old, new)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "example.yaml").write_text(text, encoding="utf-8")
        shutil.copy(ROOT / "secrets.yaml", tmp / "secrets.yaml")
        (tmp / "components").symlink_to(ROOT / "components")
        proc = subprocess.run(
            [ESPHOME, "config", str(tmp / "example.yaml")],
            capture_output=True,
            text=True,
            check=False,
        )
    output = proc.stdout + proc.stderr
    if must_contain is None:
        return None if proc.returncode == 0 else f"{name}: expected to pass, got:\n{output[-1500:]}"
    if proc.returncode == 0:
        return f"{name}: expected a validation error, but the config passed"
    if must_contain not in output:
        return f"{name}: failed, but without mentioning {must_contain!r}:\n{output[-1500:]}"
    return None


def main():
    failures = [msg for case in CASES if (msg := run_case(*case))]
    for msg in failures:
        print("FAIL", msg)
    print(f"config: {len(CASES) - len(failures)} of {len(CASES)} cases as expected")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
