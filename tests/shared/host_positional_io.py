# SPDX-License-Identifier: GPL-3.0-or-later
"""Provide serialized positional file I/O for host fixtures."""
import os


def _pread(fd, size, offset):
    current = os.lseek(fd, 0, os.SEEK_CUR)
    try:
        os.lseek(fd, offset, os.SEEK_SET)
        return os.read(fd, size)
    finally:
        os.lseek(fd, current, os.SEEK_SET)


def _pwrite(fd, data, offset):
    current = os.lseek(fd, 0, os.SEEK_CUR)
    try:
        os.lseek(fd, offset, os.SEEK_SET)
        return os.write(fd, data)
    finally:
        os.lseek(fd, current, os.SEEK_SET)


def install(module=os):
    """Add POSIX-shaped helpers only when the host lacks native support."""
    if not hasattr(module, 'pread'):
        module.pread = _pread
    if not hasattr(module, 'pwrite'):
        module.pwrite = _pwrite
