#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Native Windows heap reachability checks used by the host test harness."""

import os
from pathlib import Path
import re
import shutil
import subprocess


MARKER = b"MANGROVE_WINDOWS_HEAP_CHECK_BINARY"
SCAN_COMPLETE = "MANGROVE_HEAP_SCAN_COMPLETE"


def environment_value(environment, name, default=None):
    """Read a Windows environment key from native or copied mappings.

    ``os.environ`` is case-insensitive on Windows, but ``dict(os.environ)``
    uses ordinary case-sensitive dictionary lookup. Tests often pass copied
    environments to child processes, so platform keys must be matched without
    relying on their original spelling.
    """
    value = environment.get(name)
    if value is not None:
        return value
    folded = name.casefold()
    for key, value in environment.items():
        if str(key).casefold() == folded:
            return value
    return default


def find_cdb(environment=None):
    environment = os.environ if environment is None else environment
    configured = environment_value(environment, "MANGROVE_WINDOWS_CDB", "").strip()
    if configured:
        candidate = Path(configured).expanduser()
        if candidate.is_file():
            return candidate.resolve()
        raise FileNotFoundError(
            f"MANGROVE_WINDOWS_CDB does not name a file: {configured}")

    for name in ("cdb.exe", "cdb"):
        found = shutil.which(name, path=environment_value(environment, "PATH"))
        if found:
            return Path(found).resolve()

    roots = []
    for variable in ("ProgramFiles(x86)", "ProgramFiles"):
        value = environment_value(environment, variable)
        if value:
            roots.append(Path(value) / "Windows Kits" / "10" /
                         "Debuggers" / "x64" / "cdb.exe")
    for candidate in roots:
        if candidate.is_file():
            return candidate.resolve()
    raise FileNotFoundError(
        "Windows Debugging Tools CDB was not found. Install the Windows SDK "
        "Debugging Tools component or set MANGROVE_WINDOWS_CDB.")


def find_symchk(cdb=None, environment=None):
    environment = os.environ if environment is None else environment
    candidates = []
    if cdb is not None:
        candidates.append(Path(cdb).with_name("symchk.exe"))
    found = shutil.which("symchk.exe", path=environment_value(environment, "PATH"))
    if found:
        candidates.append(Path(found))
    for variable in ("ProgramFiles(x86)", "ProgramFiles"):
        value = environment_value(environment, variable)
        if value:
            candidates.append(Path(value) / "Windows Kits" / "10" /
                              "Debuggers" / "x64" / "symchk.exe")
    for candidate in candidates:
        if candidate.is_file():
            return candidate.resolve()
    raise FileNotFoundError(
        "Windows Debugging Tools SymChk was not found beside CDB or on PATH.")


def symbol_cache(repository, environment=None):
    environment = os.environ if environment is None else environment
    configured = environment_value(
        environment, "MANGROVE_WINDOWS_SYMBOL_CACHE", "").strip()
    path = Path(configured).expanduser() if configured else Path(repository) / "build" / "windows-symbols"
    if not path.is_absolute():
        path = Path(repository) / path
    return path.resolve()


def ntdll_symbol_available(cache):
    cache = Path(cache)
    return cache.is_dir() and next(cache.rglob("ntdll.pdb"), None) is not None


def verify_ntdll_symbols(cache, environment=None, cdb=None):
    """Verify that the local cache has symbols matching this Windows build."""
    environment = os.environ if environment is None else environment
    if not ntdll_symbol_available(cache):
        return False, f"no ntdll.pdb was found in {cache}"
    windir = (environment_value(environment, "WINDIR") or
              environment_value(environment, "SystemRoot"))
    if not windir:
        return False, "WINDIR is not set"
    image = Path(windir) / "System32" / "ntdll.dll"
    if not image.is_file():
        return False, f"the system image was not found: {image}"
    try:
        symchk = find_symchk(cdb, environment)
        result = subprocess.run(
            [str(symchk), "/if", str(image), "/s", str(cache), "/q"],
            capture_output=True, text=True, timeout=60, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        return False, f"SymChk could not validate cached ntdll symbols: {error}"
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip()
        return False, (f"cached symbols do not match {image} "
                       f"(SymChk exit {result.returncode})" +
                       (f": {detail}" if detail else ""))
    return True, f"matching ntdll symbols verified with {symchk.name}"


def scan_commands_file(path):
    Path(path).write_text(
        "sxd 40000015\n"
        "sxd c0000005\n"
        "sxe epr\n"
        "g\n"
        ".lastevent\n"
        "!heap -l\n"
        f".echo {SCAN_COMPLETE}\n"
        "q\n",
        encoding="ascii")


def has_test_marker(path):
    try:
        with Path(path).open("rb") as executable:
            return MARKER in executable.read()
    except OSError:
        return False


def summarize_scan(log_path):
    path = Path(log_path)
    if not path.is_file() or path.stat().st_size > 64 * 1024 * 1024:
        return "error", "missing or oversized CDB heap log"
    text = path.read_text(encoding="utf-8", errors="replace")
    if not re.search(rf"(?m)^{re.escape(SCAN_COMPLETE)}\s*$", text):
        return "error", "CDB did not complete the Windows heap scan"
    if any(message in text for message in (
            "Invalid type information", "Unable to read", "Unable to get",
            "Extension exception", "Failed to")):
        return "error", "CDB could not inspect the process heaps"
    if "No potential unreachable blocks were detected." in text:
        return "clean", "no unreachable process-heap blocks"
    counts = re.findall(
        r"(\d+) potential unreachable blocks were detected\.", text)
    if counts:
        count = int(counts[-1])
        return "leak", f"{count} unreachable process-heap block(s)"
    return "error", "CDB completed without a heap leak summary"
