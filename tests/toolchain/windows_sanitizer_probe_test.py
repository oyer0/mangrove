#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate native GCC ASan and UBSan with clean and faulting controls."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/shared"))
from windows_process import run_without_error_dialogs

MEMORY_SOURCE = r"""
#include <stdlib.h>

static volatile char global_buffer[8];

int main(int argc, char **argv)
{
    if (argc < 2 || argv[1][0] == 'c') {
        char *memory = malloc(8);
        if (!memory) return 2;
        memory[0] = 1;
        free(memory);
        return 0;
    }
    if (argv[1][0] == 'h') {
        volatile char *memory = malloc(8);
        if (!memory) return 2;
        memory[8] = 1;
        free((void *)memory);
        return 0;
    }
    if (argv[1][0] == 'u') {
        volatile char *memory = malloc(8);
        if (!memory) return 2;
        free((void *)memory);
        memory[0] = 1;
        return 0;
    }
    if (argv[1][0] == 's') {
        volatile char buffer[8] = {0};
        buffer[8] = 1;
        return buffer[0];
    }
    if (argv[1][0] == 'g') {
        global_buffer[8] = 1;
        return global_buffer[0];
    }
    return 3;
}
"""

UB_SOURCE = r"""
#include <limits.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "clean") == 0) {
        volatile int value = 20;
        return value == 20 ? 0 : 1;
    }
    if (strcmp(argv[1], "overflow") == 0) {
        volatile int value = INT_MAX;
        volatile int result = value + 1;
        return result == 0;
    }
    if (strcmp(argv[1], "shift") == 0) {
        volatile unsigned count = sizeof(unsigned) * 8;
        volatile unsigned result = 1U << count;
        return (int)result;
    }
    if (strcmp(argv[1], "divide") == 0) {
        volatile int zero = 0;
        volatile int result = 1 / zero;
        return result;
    }
    return 2;
}
"""

ASSERT_SOURCE = r"""
#include <assert.h>
int main(void)
{
    assert(0 && "unattended assertion negative control");
    return 0;
}
"""

ABORT_SOURCE = r"""
#include <stdlib.h>
int main(void)
{
    abort();
}
"""

FATAL_EXCEPTION_SOURCE = r"""
#include <windows.h>
int main(void)
{
    RaiseException(0x40000015UL, EXCEPTION_NONCONTINUABLE, 0, NULL);
    return 1;
}
"""


def run(binary, case):
    return run_without_error_dialogs(
        [str(binary), case], capture_output=True, text=True, timeout=30,
        env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})


def require_report(binary, case, marker):
    result = run(binary, case)
    if result.returncode == 0 or marker not in result.stderr:
        raise AssertionError(
            f"{case} was not detected ({marker}): exit={result.returncode}; "
            f"stdout={result.stdout!r}; stderr={result.stderr!r}")


def main():
    if sys.platform != "win32":
        raise SystemExit("this probe validates native Windows GCC sanitizer runtimes")
    if len(sys.argv) != 2:
        raise SystemExit("usage: windows_sanitizer_probe_test.py <mingw-gcc>")

    (ROOT / "build").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="mangrove-sanitizer-",
                                     dir=ROOT / "build") as directory:
        folder = Path(directory)
        assertion_source = folder / "assertion.c"
        assertion_source.write_text(ASSERT_SOURCE)
        assertion = folder / "assertion.exe"
        subprocess.run([
            sys.argv[1], "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
            "-Werror", str(assertion_source), "-o", str(assertion),
        ], check=True)
        assertion_result = run(assertion, "assert")
        if (assertion_result.returncode != 3 or
                "Assertion failed:" not in assertion_result.stderr):
            raise AssertionError(
                "assertion process did not preserve its native diagnostic "
                "and MinGW exit status 3: "
                f"exit={assertion_result.returncode}; "
                f"stderr={assertion_result.stderr!r}")

        abort_source = folder / "abort.c"
        abort_source.write_text(ABORT_SOURCE)
        abort_binary = folder / "abort.exe"
        subprocess.run([
            sys.argv[1], "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
            "-Werror", str(abort_source), "-o", str(abort_binary),
        ], check=True)
        abort_result = run(abort_binary, "abort")
        if abort_result.returncode == 0:
            raise AssertionError(
                "abort process unexpectedly returned success: "
                f"exit={abort_result.returncode}; "
                f"stdout={abort_result.stdout!r}; "
                f"stderr={abort_result.stderr!r}")

        exception_source = folder / "fatal_exception.c"
        exception_source.write_text(FATAL_EXCEPTION_SOURCE)
        exception_binary = folder / "fatal_exception.exe"
        subprocess.run([
            sys.argv[1], "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
            "-Werror", str(exception_source), "-o", str(exception_binary),
        ], check=True)
        exception_result = run(exception_binary, "fatal")
        if (exception_result.returncode & 0xFFFFFFFF) != 0x40000015:
            raise AssertionError(
                "fatal application exception status was not preserved: "
                f"exit={exception_result.returncode}; "
                f"stdout={exception_result.stdout!r}; "
                f"stderr={exception_result.stderr!r}")

        memory_source = folder / "memory.c"
        memory_source.write_text(MEMORY_SOURCE)
        asan = folder / "asan.exe"
        subprocess.run([
            sys.argv[1], "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
            "-Werror", "-Wno-use-after-free", "-fsanitize=address",
            "-fno-sanitize-recover=all",
            str(memory_source), "-o", str(asan),
        ], check=True)
        if run(asan, "clean").returncode != 0:
            raise AssertionError("ASan clean control failed")
        for case, marker in (
                ("heap", "heap-buffer-overflow"),
                ("uaf", "heap-use-after-free"),
                ("stack", "stack-buffer-overflow"),
                ("global", "global-buffer-overflow")):
            require_report(asan, case, marker)

        ub_source = folder / "undefined.c"
        ub_source.write_text(UB_SOURCE)
        ubsan = folder / "ubsan.exe"
        subprocess.run([
            sys.argv[1], "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
            "-Werror", "-fsanitize=undefined", "-fno-sanitize-recover=all",
            str(ub_source), "-o", str(ubsan),
        ], check=True)
        if run(ubsan, "clean").returncode != 0:
            raise AssertionError("UBSan clean control failed")
        for case in ("overflow", "shift", "divide"):
            require_report(ubsan, case, "runtime error:")

    print("PASS: GCC ASan heap/stack/global overflow and use-after-free; "
          "UBSan signed overflow, invalid shift and division by zero; "
          "clean controls pass and expected failures captured without dialogs")


if __name__ == "__main__":
    main()
