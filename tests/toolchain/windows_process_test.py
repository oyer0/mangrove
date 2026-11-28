#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify child error-mode inheritance, captured output, and exit status."""
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/shared"))
from windows_process import run_without_error_dialogs


def main():
    if sys.platform != "win32":
        raise SystemExit("this test validates Windows process error-mode inheritance")

    child = (
        "import ctypes,sys; "
        "mode=ctypes.WinDLL('kernel32').GetErrorMode(); "
        "required=0x0001|0x0002|0x8000; "
        "print(f'error-mode={mode:#x}'); "
        "sys.exit(37 if mode & required == required else 38)"
    )
    result = run_without_error_dialogs(
        [sys.executable, "-c", child], capture_output=True, text=True, timeout=10)
    if result.returncode != 37:
        raise AssertionError(
            f"child error mode/status mismatch: status={result.returncode}; "
            f"stdout={result.stdout!r}; stderr={result.stderr!r}")
    if "error-mode=" not in result.stdout:
        raise AssertionError(f"child output was not captured: {result.stdout!r}")

    # Optional suites may be invoked directly without PYTHONPATH. Require the
    # shared build helper to initialize the policy inside that interpreter.
    shared = str(ROOT / "tests/shared")
    standalone = (
        "import ctypes,os,sys; "
        "kernel32=ctypes.WinDLL('kernel32'); kernel32.SetErrorMode(0); "
        f"sys.path.insert(0,{shared!r}); import host_build; "
        "required=0x8003; "
        "assert kernel32.GetErrorMode() & required == required; "
        "print('standalone-policy-ready',flush=True); os.abort()"
    )
    clean_env = {key: value for key, value in os.environ.items()
                 if key.upper() != "PYTHONPATH"}
    result = run_without_error_dialogs(
        [sys.executable, "-c", standalone], env=clean_env,
        capture_output=True, text=True, timeout=10)
    if result.returncode != 3 or "standalone-policy-ready" not in result.stdout:
        raise AssertionError(f"standalone host-build process policy failed: {result!r}")

    abort = run_without_error_dialogs(
        [sys.executable, "-c", "import os; os.abort()"],
        capture_output=True, text=True, timeout=10)
    if abort.returncode != 3:
        raise AssertionError(
            f"suppressed CRT abort status mismatch: status={abort.returncode}; "
            f"stdout={abort.stdout!r}; stderr={abort.stderr!r}")

    runner = ROOT / "tests/shared/windows_test_process.py"
    process = run_without_error_dialogs(
        [sys.executable, str(runner), "--", sys.executable, "-c",
         "print('runner-output'); raise SystemExit(37)"],
        capture_output=True, text=True, timeout=10)
    if process.returncode != 37 or "runner-output" not in process.stdout:
        raise AssertionError(
            f"shared runner lost child status/output: status={process.returncode}; "
            f"stdout={process.stdout!r}; stderr={process.stderr!r}")

    ntstatus = 0xC000001D
    process = run_without_error_dialogs(
        [sys.executable, str(runner), "--", sys.executable, "-c",
         f"raise SystemExit({ntstatus})"],
        capture_output=True, text=True, timeout=10)
    if process.returncode != ntstatus:
        raise AssertionError(
            f"shared runner changed NTSTATUS exit value: {process.returncode:#x}")
    print("PASS: child inherited process-local crash-dialog suppression; "
          "standalone host-build helper installed the same policy; "
          "CRT abort exited unattended; shared runner preserved output, "
          "Win32 status, and NTSTATUS exits")


if __name__ == "__main__":
    main()
