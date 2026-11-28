#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Discover and validate a native MinGW GCC with working ASan and UBSan."""

from pathlib import Path
import os
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
PROBE = ROOT / "tests" / "toolchain" / "windows_sanitizer_probe_test.py"
TIMEOUT_SECONDS = 180


class CandidateError(Exception):
    pass


def resolve_explicit(value):
    """Resolve a configured executable without silently selecting another."""
    candidate_path = Path(value).expanduser()
    if candidate_path.is_absolute() or "/" in value or "\\" in value:
        candidate = candidate_path
    else:
        found = shutil.which(value)
        candidate = Path(found) if found else candidate_path
    if not candidate.is_file():
        raise CandidateError(f"configured compiler does not exist: {value}")
    return candidate.resolve()


def local_candidates():
    """Find GCC executables in conventional repository-local toolchain roots."""
    for root in (ROOT / "build" / "toolchains", ROOT / "toolchains"):
        if not root.is_dir():
            continue
        # Toolchains are installed as <distribution>/bin/gcc.exe. Searching
        # this one level avoids traversing target sysroots and package trees.
        for bin_dir in sorted(root.glob("*/bin")):
            for name in ("gcc.exe", "gcc"):
                candidate = bin_dir / name
                if candidate.is_file():
                    yield candidate.resolve()


def path_candidates():
    """Enumerate GCC commands already available on this process's PATH."""
    for entry in os.environ.get("PATH", "").split(os.pathsep):
        if not entry:
            continue
        folder = Path(entry.strip('"'))
        for name in ("gcc.exe", "gcc"):
            candidate = folder / name
            if candidate.is_file():
                yield candidate.resolve()

    # Also honor PATHEXT and any PATH syntax understood by the host runtime.
    for name in ("gcc.exe", "gcc"):
        found = shutil.which(name)
        if found:
            yield Path(found).resolve()


def unique_candidates(candidates):
    seen = set()
    for candidate in candidates:
        key = os.path.normcase(str(candidate))
        if key not in seen:
            seen.add(key)
            yield candidate


def candidate_environment(candidate):
    """Set DLL lookup only for child validation processes, never this process."""
    environment = os.environ.copy()
    current_path = environment.get("PATH", "")
    compiler_dir = str(candidate.parent)
    selected = os.path.normcase(compiler_dir)
    path_entries = [entry for entry in current_path.split(os.pathsep)
                    if entry and os.path.normcase(entry.strip('"')) != selected]
    environment["PATH"] = os.pathsep.join([compiler_dir, *path_entries])
    return environment


def run_checked(arguments, environment, timeout=30):
    try:
        return subprocess.run(
            [str(argument) for argument in arguments],
            capture_output=True, text=True, timeout=timeout,
            env=environment, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise CandidateError(f"could not run compiler: {error}") from error


def validate(candidate):
    if not candidate.is_file():
        raise CandidateError(f"compiler executable does not exist: {candidate}")
    environment = candidate_environment(candidate)
    target_result = run_checked([candidate, "-dumpmachine"], environment)
    if target_result.returncode != 0:
        raise CandidateError(
            f"-dumpmachine failed (exit {target_result.returncode}): "
            f"{target_result.stderr.strip() or target_result.stdout.strip()}")
    target = target_result.stdout.strip()
    if not re.match(r"^x86_64-w64-mingw32(?:$|[-_])", target, re.IGNORECASE):
        raise CandidateError(
            f"target is {target!r}; expected a native x86_64-w64-mingw32 GCC")

    probe_result = run_checked(
        [sys.executable, PROBE, candidate], environment,
        timeout=TIMEOUT_SECONDS)
    if probe_result.returncode != 0:
        detail = (probe_result.stderr.strip() or probe_result.stdout.strip())
        if len(detail) > 2400:
            detail = "…" + detail[-2400:]
        raise CandidateError(
            "native sanitizer capability probe failed "
            f"(exit {probe_result.returncode}):\n{detail}")
    return target, probe_result.stdout.strip()


def main():
    if sys.platform != "win32":
        print("error: this helper discovers native Windows MinGW GCC only",
              file=sys.stderr)
        return 2

    configured = os.environ.get("MANGROVE_SANITIZER_CC", "").strip()
    failures = []
    if configured:
        try:
            candidate = resolve_explicit(configured)
            target, probe_summary = validate(candidate)
        except CandidateError as error:
            print(f"error: MANGROVE_SANITIZER_CC={configured!r} is unusable: "
                  f"{error}", file=sys.stderr)
            print("Install/configure a native x86_64 MinGW-w64 GCC whose "
                  "ASan and UBSan runtimes pass the probe, then set "
                  "MANGROVE_SANITIZER_CC to its gcc.exe path.",
                  file=sys.stderr)
            return 2
        print(f"validated {candidate} ({target}); {probe_summary}",
              file=sys.stderr)
        print(str(candidate).replace("\\", "/"))
        return 0

    candidates = unique_candidates(
        list(local_candidates()) + list(path_candidates()))
    for candidate in candidates:
        try:
            target, probe_summary = validate(candidate)
        except CandidateError as error:
            failures.append(f"  {candidate}: {error}")
            continue
        print(f"validated {candidate} ({target}); {probe_summary}",
              file=sys.stderr)
        # stdout is intentionally machine-readable for direct Make use.
        print(str(candidate).replace("\\", "/"))
        return 0

    print("error: no native Windows x86_64 MinGW GCC passed the real ASan "
          "and UBSan compile/run controls.", file=sys.stderr)
    if failures:
        print("Candidates checked:\n" + "\n".join(failures), file=sys.stderr)
    else:
        print("No gcc.exe was found in build/toolchains/*/bin, "
              "toolchains/*/bin, or PATH.", file=sys.stderr)
    print("Install a compatible MinGW-w64 GCC or set "
          "MANGROVE_SANITIZER_CC to its gcc.exe path. The helper does not "
          "change the persistent or parent-process PATH.", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
