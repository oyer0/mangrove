#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify QEMU extraction paths reject redirected Windows ancestors."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from extract_qemu_windows import prepare_destination


def reject(destination, repository):
    try:
        prepare_destination(destination, repository)
    except RuntimeError:
        return
    raise AssertionError(f"unsafe extraction destination was accepted: {destination}")


def make_junction(link, target):
    command = "mklink /J " + subprocess.list2cmdline([str(link), str(target)])
    result = subprocess.run(
        command, shell=True, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise AssertionError(
            f"unable to create test junction: {result.stdout}{result.stderr}")


def main():
    if os.name != "nt":
        raise SystemExit("this test requires native Windows path semantics")

    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="qemu-extract-path-", dir=build) as temp:
        workspace = Path(temp)
        repository = workspace / "repo"
        repository.mkdir()
        outside = workspace / "outside"
        outside.mkdir()

        safe = prepare_destination(repository / "build" / "qemu-source", repository)
        if not safe.is_relative_to(repository.resolve()) or any(safe.iterdir()):
            raise AssertionError("a normal empty repository-local path was rejected")

        reject(outside / "qemu-source", repository)
        if any(outside.iterdir()):
            raise AssertionError("an outside destination was modified")

        final_link_root = workspace / "final-link-repo"
        (final_link_root / "build").mkdir(parents=True)
        final_link = final_link_root / "build" / "qemu-source"
        os.symlink(outside, final_link, target_is_directory=True)
        try:
            reject(final_link, final_link_root)
        finally:
            final_link.unlink()

        symlink_root = workspace / "symlink-repo"
        symlink_root.mkdir()
        os.symlink(outside, symlink_root / "build", target_is_directory=True)
        try:
            reject(symlink_root / "build" / "qemu-source", symlink_root)
        finally:
            (symlink_root / "build").unlink()

        junction_root = workspace / "junction-repo"
        junction_root.mkdir()
        junction = junction_root / "build"
        make_junction(junction, outside)
        try:
            reject(junction / "qemu-source", junction_root)
        finally:
            os.rmdir(junction)

        nonempty_root = workspace / "nonempty-repo"
        nonempty = nonempty_root / "build" / "qemu-source"
        nonempty.mkdir(parents=True)
        (nonempty / "existing.txt").write_text("keep", encoding="ascii")
        reject(nonempty, nonempty_root)
        if (nonempty / "existing.txt").read_text(encoding="ascii") != "keep":
            raise AssertionError("a nonempty destination was modified")

    print("PASS: QEMU extraction accepts empty local paths and rejects outside, "
          "symlink, junction, and nonempty destinations")


if __name__ == "__main__":
    main()
