#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Safely extract a verified QEMU source archive on Windows."""

import argparse
import errno
import os
import posixpath
import stat
import tarfile
from pathlib import Path, PurePosixPath


def prepare_destination(destination, repository_root=None):
    """Create an empty repository-local destination without following links."""
    root = (Path(repository_root) if repository_root is not None else
            Path(__file__).resolve().parents[1]).resolve(strict=True)
    requested = Path(os.path.abspath(os.fspath(destination)))
    try:
        relative = requested.relative_to(root)
    except ValueError as error:
        raise RuntimeError(
            f"destination must be inside the repository: {requested}") from error
    if not relative.parts:
        raise RuntimeError("destination must be a new repository subdirectory")

    current = root
    reparse_point = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x0400)
    for component in relative.parts:
        current = current / component
        try:
            current.lstat()
        except FileNotFoundError:
            try:
                current.mkdir()
            except FileExistsError:
                pass
        try:
            info = current.lstat()
        except FileNotFoundError as error:
            raise RuntimeError(
                f"destination path disappeared during validation: {current}") from error
        if getattr(info, "st_file_attributes", 0) & reparse_point:
            raise RuntimeError(
                f"destination path contains a symbolic link or reparse point: {current}")
        if not stat.S_ISDIR(info.st_mode):
            raise RuntimeError(f"destination path component is not a directory: {current}")

    resolved = current.resolve(strict=True)
    try:
        resolved.relative_to(root)
    except ValueError as error:
        raise RuntimeError(
            f"resolved destination escapes the repository: {resolved}") from error
    if any(resolved.iterdir()):
        raise RuntimeError(f"destination is not empty: {resolved}")
    return resolved


def _target_is_directory(member, members_by_name, names, seen=frozenset()):
    target = posixpath.normpath(
        posixpath.join(posixpath.dirname(member.name), member.linkname))
    if target in seen:
        return False
    target_member = members_by_name.get(target)
    if target_member is not None and target_member.isdir():
        return True
    if any(name.startswith(target.rstrip("/") + "/") for name in names):
        return True
    if target_member is not None and target_member.issym():
        return _target_is_directory(
            target_member, members_by_name, names, seen | {target})
    return False


def extract_archive(archive_path, destination, version, repository_root=None):
    if os.name != "nt":
        raise RuntimeError("this extraction procedure is for Windows hosts")

    archive_path = Path(archive_path)
    destination = prepare_destination(destination, repository_root)

    root_name = f"qemu-{version}"
    x11_link = f"{root_name}/roms/edk2/EmulatorPkg/Unix/Host/X11IncludeHack"
    x11_target = "/opt/X11/include"

    with tarfile.open(archive_path, "r:xz") as archive:
        members = archive.getmembers()
        names = {member.name for member in members}
        if len(names) != len(members):
            raise RuntimeError("archive contains duplicate member paths")
        members_by_name = {member.name: member for member in members}

        links = [member for member in members if member.issym()]
        if any(member.islnk() for member in members):
            raise RuntimeError("archive contains unsupported hard links")
        if not any(member.name == x11_link and member.linkname == x11_target
                   for member in links):
            raise RuntimeError("expected Unix-only X11 include link was not found")

        for member in members:
            if member.name != root_name and not member.name.startswith(root_name + "/"):
                raise RuntimeError(f"unexpected archive path: {member.name}")
            if not (member.name == x11_link and member.linkname == x11_target):
                tarfile.data_filter(member, str(destination))

        link_names = {member.name for member in links}
        for member in members:
            components = member.name.split("/")
            if any("/".join(components[:index]) in link_names
                   for index in range(1, len(components))):
                raise RuntimeError(
                    f"archive member is nested below a symlink: {member.name}")

        regular_members = [member for member in members if not member.issym()]
        archive.extractall(destination, members=regular_members,
                           filter=tarfile.data_filter)

        created_links = 0
        skipped_links = 0
        for member in links:
            if member.name == x11_link and member.linkname == x11_target:
                skipped_links += 1
                continue
            filtered = tarfile.data_filter(member, str(destination))
            link_path = destination.joinpath(
                *PurePosixPath(filtered.name).parts)
            link_path.parent.mkdir(parents=True, exist_ok=True)
            if os.path.lexists(link_path):
                raise RuntimeError(f"refusing to replace existing path: {link_path}")
            try:
                os.symlink(
                    os.path.normpath(filtered.linkname), link_path,
                    target_is_directory=_target_is_directory(
                        member, members_by_name, names))
            except OSError as error:
                if (getattr(error, "winerror", None) == 1314 or
                        error.errno in (errno.EPERM, errno.EACCES)):
                    raise RuntimeError(
                        "Windows denied symbolic-link creation; enable Developer "
                        "Mode or grant Create symbolic links permission") from error
                raise
            created_links += 1

    source_root = destination / root_name
    if not (source_root / "configure").is_file():
        raise RuntimeError("QEMU configure script was not extracted")
    return created_links, skipped_links


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", required=True, type=Path)
    parser.add_argument("--destination", required=True, type=Path)
    parser.add_argument("--version", required=True)
    args = parser.parse_args()
    try:
        created, skipped = extract_archive(
            args.archive, args.destination, args.version)
    except (OSError, tarfile.TarError, RuntimeError, ValueError) as error:
        parser.error(str(error))
    print(f"Created {created} symbolic links; skipped {skipped} Unix-only link.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
