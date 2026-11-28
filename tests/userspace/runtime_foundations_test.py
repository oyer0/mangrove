#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Focused production-source tests for libc runtime and ABI contracts."""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CC = sys.argv[1] if len(sys.argv) > 1 else "gcc"
ELF_CC = sys.argv[2] if len(sys.argv) > 2 else None
HOST_ABI_FLAGS = ("-DMANGROVE_HOST_ABI_TEST", "-DMANGROVE_WCHAR_TYPE=int",
                  "-DMANGROVE_WINT_TYPE=__UINT32_TYPE__") \
    if sys.platform == "win32" else ()
BASE = [CC, "-std=gnu17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
        "-fno-builtin", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all"]
RENAMED_STRING = ["strlen", "strcmp", "strncmp", "strchr", "strcpy",
                  "strncpy", "strncat", "memset", "memcpy", "memmove",
                  "memcmp", "strerror"]
CTYPE = ["isalnum", "isalpha", "isblank", "iscntrl", "isdigit", "isgraph",
         "islower", "isprint", "ispunct", "isspace", "isupper", "isxdigit",
         "tolower", "toupper"]
STDLIB = ["malloc", "aligned_alloc", "calloc", "realloc", "free", "abort", "atexit",
          "at_quick_exit", "exit", "quick_exit", "_Exit", "abs", "labs",
          "llabs", "div", "ldiv", "lldiv", "getenv", "system", "rand",
          "srand", "strtol", "strtoul", "strtoll", "strtoull", "atoi",
          "atol", "atoll", "bsearch", "qsort", "strtoimax", "strtoumax",
          "imaxabs", "imaxdiv", "atof"]


def run(args, *, expected=0):
    try:
        result = subprocess.run(args, cwd=ROOT, text=True, capture_output=True,
                                timeout=30,
                                env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0",
                                     "LC_ALL": "C"})
    except subprocess.TimeoutExpired as error:
        def output_text(value):
            if isinstance(value, bytes):
                return value.decode(errors="replace")
            return value or ""
        detail = output_text(error.stdout) + output_text(error.stderr)
        raise RuntimeError(f"command timed out after {error.timeout}s: {args}\n{detail}") from error
    if result.returncode != expected:
        raise RuntimeError(f"command status {result.returncode}, expected {expected}: "
                           f"{' '.join(map(str, args))}\n{result.stdout}{result.stderr}")
    return result


def compile_object(folder, source, name, definitions=(), includes=True):
    output = folder / (name + ".o")
    command = BASE.copy()
    if includes:
        command += ["-nostdinc", "-I" + str(ROOT / "libc/include"),
                    "-I" + str(ROOT / "include")]
    command += ["-c", str(ROOT / source), "-o", str(output)]
    command += ["-D" + item for item in definitions]
    run(command)
    return output


def link_fixture(folder, source, name, objects, definitions=()):
    output = folder / name
    command = BASE + [str(ROOT / source)] + [str(item) for item in objects]
    command += ["-o", str(output)] + ["-D" + item for item in definitions]
    run(command)
    return output


def main():
    with tempfile.TemporaryDirectory(prefix="mangrove-runtime-foundations-") as temp:
        folder = Path(temp)
        for index, header in enumerate(sorted((ROOT / "libc/include").rglob("*.h"))):
            relative = header.relative_to(ROOT / "libc/include").as_posix()
            source = folder / f"header-{index}.c"
            source.write_text(f"#include <{relative}>\nint main(void) {{ return 0; }}\n")
            run([CC, "-std=gnu17", "-Wall", "-Wextra", "-Werror", "-fno-builtin",
                 "-nostdinc", "-I" + str(ROOT / "libc/include"),
                 "-I" + str(ROOT / "include"), *HOST_ABI_FLAGS,
                 "-fsyntax-only", str(source)])
        print("Public C header self-containment: PASS")
        for macro in ("", "-DRUNTIME_MG_FIRST"):
            for wchar_first in ("", "-DRUNTIME_WCHAR_STDINT_FIRST"):
                command = [CC, "-std=c17", "-pedantic", "-Wall", "-Wextra",
                           "-Werror", "-nostdinc", "-I" + str(ROOT / "libc/include"),
                           "-I" + str(ROOT / "include"), *HOST_ABI_FLAGS, macro,
                           wchar_first, "-fsyntax-only",
                           str(ROOT / "tests/userspace/runtime_headers_probe.c")]
                run([item for item in command if item])
        if sys.platform == "win32":
            if not ELF_CC:
                raise RuntimeError("Windows ABI verification requires the configured x86-64 ELF GCC")
            for macro in ("", "-DRUNTIME_MG_FIRST"):
                for wchar_first in ("", "-DRUNTIME_WCHAR_STDINT_FIRST"):
                    command = [ELF_CC, "-std=c17", "-pedantic", "-Wall", "-Wextra",
                               "-Werror", "-nostdinc", "-I" + str(ROOT / "libc/include"),
                               "-I" + str(ROOT / "include"), macro, wchar_first,
                               "-fsyntax-only",
                               str(ROOT / "tests/userspace/runtime_headers_probe.c")]
                    run([item for item in command if item])
            run([ELF_CC, "-std=c17", "-pedantic", "-Wall", "-Wextra",
                 "-Werror", "-I" + str(ROOT / "libc/include"), "-fsyntax-only",
                 str(ROOT / "tests/userspace/tgmath_probe.c")])
            print("Mangrove LP64/SysV ABI types on x86-64 ELF GCC: PASS")
        headers = folder / "runtime-headers"
        run([CC, "-std=c17", "-pedantic", "-Wall", "-Wextra", "-Werror",
             "-nostdinc", "-I" + str(ROOT / "libc/include"),
             "-I" + str(ROOT / "include"), *HOST_ABI_FLAGS,
             str(ROOT / "tests/userspace/runtime_headers_probe.c"),
             "-o", str(headers)])
        run([headers])
        print("C17 headers, Mangrove wchar_t, include order and va_copy: PASS")

        errno = compile_object(folder, "libc/src/errno.c", "errno",
                               ["__errno_location=probe_errno_location"])

        ctype_objects = [compile_object(folder, "libc/src/ctype.c", "ctype",
                        [name + "=probe_" + name for name in CTYPE])]
        stdlib_objects = [compile_object(folder, "libc/src/stdlib.c", "stdlib",
                         ["__errno_location=probe_errno_location"] +
                         [name + "=probe_" + name for name in STDLIB + CTYPE] +
                         (["MANGROVE_HOST_LP64_TEST",
                           "__mg_host_strtol64=probe_lp64_strtol",
                           "__mg_host_strtoul64=probe_lp64_strtoul"]
                          if sys.platform == "win32" else []))]
        float_object = compile_object(folder, "libc/src/floatconv.c", "floatconv",
                                      ["__errno_location=probe_errno_location"])
        libc_probe = link_fixture(
            folder, "tests/userspace/runtime_libc_probe.c", "runtime-libc",
            ctype_objects + stdlib_objects + [float_object, errno],
            ("MANGROVE_WINDOWS_HOST_TEST",) if sys.platform == "win32" else ())
        run([libc_probe])
        print("ASCII C ctype, integer conversion, errno, qsort/bsearch and rand: PASS")

        memory = compile_object(folder, "libc/src/allocator.c", "allocator",
                                ["__errno_location=probe_errno_location"] +
                                [name + "=probe_" + name for name in
                                 ["malloc", "aligned_alloc", "calloc", "realloc", "free", "memset", "memcpy"]])
        string = compile_object(folder, "libc/src/string.c", "string",
                                [name + "=probe_" + name for name in
                                 ["strlen", "strcmp", "strncmp", "strchr", "strrchr", "strstr",
                                  "strpbrk", "strspn", "strcspn", "strcpy", "strcat", "strncpy", "strncat",
                                  "strcoll", "strxfrm", "memchr", "memset", "memcpy", "memmove", "memcmp"]])
        memory_probe = link_fixture(folder, "tests/userspace/runtime_allocator_probe.c",
                                    "runtime-allocator", [memory, string, errno])
        run([memory_probe])
        print("Allocator alignment, calloc overflow, failed realloc preservation: PASS")

        exit_defs = ["__errno_location=probe_errno_location"] + [
            f"{name}=probe_{name}" for name in
            ["abort", "atexit", "at_quick_exit", "exit", "quick_exit"]]
        exit_defs.append("_Exit=probe_immediate_exit")
        exit_object = compile_object(folder, "libc/src/exit.c", "exit", exit_defs)
        exit_probe_source = compile_object(
            folder, "tests/userspace/runtime_exit_probe.c", "runtime-exit-probe",
            includes=False)
        exit_probe = folder / "runtime-exit"
        run(BASE + [str(exit_probe_source), str(exit_object), "-o", str(exit_probe)])
        for mode in ("normal", "quick", "immediate", "capacity"):
            run([exit_probe, mode])
        expected_abort = 0xC000001D if os.name == "nt" else -signal.SIGILL
        run([exit_probe, "abort"], expected=expected_abort)
        print("Exit status, callback order/registration/capacity and abort trap: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
