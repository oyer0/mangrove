#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check Windows heap reachability controls through the shared process hook."""

import os
import ctypes
import gc
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "shared"))
from windows_heap_leak import (find_cdb, has_test_marker, symbol_cache,
                               verify_ntdll_symbols)


SOURCE = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile uintptr_t hidden_pointer;
static void *volatile reachable_pointer;

__attribute__((noinline)) static void direct_leak(void)
{
    void *pointer = malloc(137);
    if (!pointer) abort();
    memset(pointer, 0x31, 137);
    hidden_pointer = (uintptr_t)pointer;
}

__attribute__((noinline)) static void indirect_leak(void)
{
    void **parent = malloc(sizeof(*parent));
    void *child = malloc(257);
    if (!parent || !child) abort();
    memset(child, 0x42, 257);
    parent[0] = child;
    hidden_pointer = (uintptr_t)parent;
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    if (argv[1][0] == 'c') {
        void *pointer = malloc(333);
        if (!pointer) return 2;
        free(pointer);
    } else if (argv[1][0] == 'd') {
        direct_leak();
    } else if (argv[1][0] == 'i') {
        indirect_leak();
    } else if (argv[1][0] == 'r') {
        reachable_pointer = malloc(199);
        if (!reachable_pointer) return 2;
        memset((void *)reachable_pointer, 0x53, 199);
    } else if (argv[1][0] == 's') {
        char input[128];
        if (!fgets(input, sizeof(input), stdin)) return 41;
        printf("input:%s", input);
    } else if (argv[1][0] == 'a') {
        abort();
    }
    hidden_pointer = 0;
    return argc > 2 ? 37 : 0;
}
'''


def run(binary, name, environment, *arguments, **kwargs):
    timeout = kwargs.pop("timeout", 180)
    return subprocess.run([str(binary), name, *arguments], env=environment, check=False,
                          timeout=timeout, **kwargs)


def main():
    if sys.platform != "win32":
        raise SystemExit("this probe validates native Windows heap reachability")
    compiler = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None
    if compiler is None or not compiler.is_file():
        raise SystemExit("usage: windows_heap_leak_probe_test.py <mingw-gcc>")

    cdb = find_cdb()
    # Child tests pass copied environment dictionaries, which are case
    # sensitive even on Windows. Exercise the same discovery path directly.
    copied_environment = {
        key.upper(): value for key, value in os.environ.items()
        if key.upper() not in ("MANGROVE_WINDOWS_CDB", "PATH")
    }
    if find_cdb(copied_environment) != cdb:
        raise AssertionError("CDB discovery changed for a copied Windows environment")
    symbols = symbol_cache(ROOT)
    symbols_valid, symbol_detail = verify_ntdll_symbols(symbols, cdb=cdb)
    if not symbols_valid:
        raise SystemExit(
            f"{symbol_detail}; populate {symbols} with "
            "symchk /if %WINDIR%\\System32\\ntdll.dll /s "
            '"srv*build\\windows-symbols*https://msdl.microsoft.com/download/symbols"')

    environment = os.environ.copy()
    environment.update({
        "MANGROVE_WINDOWS_TEST_PROFILE": "heap",
        "MANGROVE_WINDOWS_CDB": str(cdb),
        "MANGROVE_WINDOWS_SYMBOL_CACHE": str(symbols),
        "MANGROVE_SANITIZER_FLAGS":
            "-fsanitize=undefined -fno-sanitize-recover=all",
        "MANGROVE_SANITIZER_NAME": "undefined",
    })
    build_root = ROOT / "build"
    build_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="windows-heap-controls-",
                                     dir=build_root) as temporary:
        source = Path(temporary) / "controls.c"
        binary = Path(temporary) / "controls.exe"
        library_source = Path(temporary) / "library.c"
        library = Path(temporary) / "library.dll"
        source.write_text(SOURCE, encoding="utf-8")
        library_source.write_text(
            "__declspec(dllexport) int mangrove_library_control(void) "
            "{ return 37; }\n", encoding="ascii")
        subprocess.run([
            str(compiler), "-shared", "-Wall", "-Wextra", "-Werror",
            str(library_source), "-o", str(library)], env=environment,
            check=True, timeout=60)
        if has_test_marker(library):
            raise AssertionError(
                "an in-process shared library received executable heap instrumentation")
        loaded_library = ctypes.CDLL(str(library))
        loaded_library.mangrove_library_control.restype = ctypes.c_int
        if loaded_library.mangrove_library_control() != 37:
            raise AssertionError("shared-library host ABI control failed")
        free_library = ctypes.WinDLL("kernel32", use_last_error=True).FreeLibrary
        free_library.argtypes = [ctypes.c_void_p]
        free_library.restype = ctypes.c_int
        if not free_library(loaded_library._handle):
            raise ctypes.WinError(ctypes.get_last_error())
        loaded_library._handle = 0
        del loaded_library
        gc.collect()

        subprocess.run([
            str(compiler), "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
            "-Werror", "-fsanitize=undefined", "-fno-sanitize-recover=all",
            str(source), "-o", str(binary)], env=environment, check=True,
            timeout=60)

        cygpath = shutil.which("cygpath")
        if not cygpath:
            raise FileNotFoundError("MSYS2 cygpath is required for the Make compiler probe")
        compiler_msys = subprocess.check_output(
            [cygpath, "-u", str(compiler)], text=True).strip()
        make_binary = Path(temporary) / "make-controls.exe"
        make_command = [
            "bash", "tests/shared/windows_test_cc.sh", compiler_msys,
            "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-include", "tests/shared/windows_test_startup.h",
            "-DMANGROVE_WINDOWS_HEAP_LEAK_CHECK",
            source.relative_to(ROOT).as_posix(), "-o",
            make_binary.relative_to(ROOT).as_posix(),
        ]
        subprocess.run(make_command, cwd=ROOT, env=environment, check=True,
                       timeout=60)
        if not has_test_marker(make_binary):
            raise AssertionError("Make compiler wrapper omitted the heap-scan marker")
        make_clean = run(make_binary, "clean", environment,
                         capture_output=True, text=True, timeout=45)
        if make_clean.returncode != 0 or make_clean.stdout or make_clean.stderr:
            raise AssertionError(
                f"Make compiler wrapper did not produce a clean UBSan binary: {make_clean!r}")
        make_leak = run(make_binary, "direct", environment,
                        capture_output=True, text=True, timeout=45)
        if (make_leak.returncode != 1 or
                "1 unreachable process-heap block" not in make_leak.stderr):
            raise AssertionError(
                "Make compiler wrapper did not preserve CDB direct-leak detection: "
                f"{make_leak!r}")

        clean = run(binary, "clean", environment, capture_output=True, text=True)
        if clean.returncode != 0 or clean.stdout or clean.stderr:
            raise AssertionError(f"clean process control failed: {clean!r}")

        reachable = run(binary, "reachable", environment,
                        capture_output=True, text=True)
        if reachable.returncode != 0 or reachable.stderr:
            raise AssertionError(f"reachable allocation control failed: {reachable!r}")

        for case, expected in (("direct", "1 unreachable process-heap block"),
                               ("indirect", "2 unreachable process-heap block")):
            result = run(binary, case, environment, capture_output=True, text=True)
            if result.returncode != 1 or expected not in result.stderr:
                raise AssertionError(
                    f"{case} leak control was not rejected: status="
                    f"{result.returncode}; stderr={result.stderr!r}")

        status = run(binary, "clean", environment, "status",
                     capture_output=True, text=True)
        if status.returncode != 37:
            raise AssertionError(
                f"debugger changed the target exit status: {status.returncode}")

        input_result = subprocess.run(
            [str(binary), "stdin"], input="Mangrove input control\n",
            env=environment, capture_output=True, text=True, timeout=180)
        if input_result.returncode != 0 or input_result.stdout != \
                "input:Mangrove input control\n" or input_result.stderr:
            raise AssertionError(f"debugger changed target stdio: {input_result!r}")

        aborted = run(binary, "abort", environment,
                      capture_output=True, text=True)
        if aborted.returncode != 3:
            raise AssertionError(
                f"unattended abort control changed status: {aborted.returncode}")

    print("PASS: CDB heap reachability distinguishes clean, direct, indirect, "
          "and rooted allocations; target input, output, abort, and exit status "
          "are preserved")


if __name__ == "__main__":
    main()
