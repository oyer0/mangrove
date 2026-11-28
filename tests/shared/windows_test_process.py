#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Launch a Make-invoked host test with shared Windows dialog suppression."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/shared"))
from windows_process import run_without_error_dialogs


def main():
    if sys.platform != "win32":
        raise SystemExit("Windows test process launcher used on a non-Windows host")
    if len(sys.argv) < 3 or sys.argv[1] != "--":
        raise SystemExit("usage: windows_test_process.py -- <program> [arguments...]")
    result = run_without_error_dialogs(sys.argv[2:], stdin=sys.stdin,
                                       stdout=sys.stdout, stderr=sys.stderr)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
