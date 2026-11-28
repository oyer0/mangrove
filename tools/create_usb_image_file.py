#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Create the sparse regular-file container used by the USB image target."""
import argparse
import os
from pathlib import Path
import stat
from gpt_image import ESP_GUID, LINUX_FILESYSTEM_GUID, write_gpt

SECTOR_BYTES = 512
# Fixed ESP/root layout ends at LBA 264191, followed by 32 array sectors
# and the final backup header. The GPT tool places both copies afterward.
MIN_SECTORS = 264225
MAX_SECTORS = ((1 << 63) - 1) // SECTOR_BYTES


def _mark_sparse(fd):
    """Mark a Windows image sparse before extending it to its full capacity."""
    if os.name != 'nt':
        return

    import ctypes
    import msvcrt
    from ctypes import wintypes

    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    device_io_control = kernel32.DeviceIoControl
    device_io_control.argtypes = (
        wintypes.HANDLE, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
        wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
        wintypes.LPVOID)
    device_io_control.restype = wintypes.BOOL
    returned = wintypes.DWORD()
    fsctl_set_sparse = 0x000900c4
    handle = wintypes.HANDLE(msvcrt.get_osfhandle(fd))
    if not device_io_control(handle, fsctl_set_sparse, None, 0, None, 0,
                             ctypes.byref(returned), None):
        raise ctypes.WinError(ctypes.get_last_error())


def _set_sparse_length(fd, size):
    """Extend a marked sparse Windows file without materializing zeroes."""
    import ctypes
    import msvcrt
    from ctypes import wintypes

    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    set_pointer = kernel32.SetFilePointerEx
    set_pointer.argtypes = (wintypes.HANDLE, ctypes.c_longlong,
                            ctypes.POINTER(ctypes.c_longlong), wintypes.DWORD)
    set_pointer.restype = wintypes.BOOL
    set_end = kernel32.SetEndOfFile
    set_end.argtypes = (wintypes.HANDLE,)
    set_end.restype = wintypes.BOOL
    handle = wintypes.HANDLE(msvcrt.get_osfhandle(fd))
    if not set_pointer(handle, ctypes.c_longlong(size), None, 0):
        raise ctypes.WinError(ctypes.get_last_error())
    if not set_end(handle):
        raise ctypes.WinError(ctypes.get_last_error())


def resize_sparse_image(fd, size):
    """Resize an open regular image without allocating its unwritten space."""
    if not stat.S_ISREG(os.fstat(fd).st_mode):
        raise ValueError('sparse image must be a regular file')
    if os.name != 'nt':
        os.ftruncate(fd, size)
        return
    position = os.lseek(fd, 0, os.SEEK_CUR)
    try:
        _mark_sparse(fd)
        _set_sparse_length(fd, size)
    finally:
        os.lseek(fd, position, os.SEEK_SET)


def sector_count(text):
    if not text.isascii() or not text.isdecimal():
        raise argparse.ArgumentTypeError('sector count must be decimal digits')
    value = int(text)
    if value < MIN_SECTORS or value > MAX_SECTORS:
        raise argparse.ArgumentTypeError(
            f'sector count must be between {MIN_SECTORS} and {MAX_SECTORS}')
    return value


def create_image(path, sectors):
    if not MIN_SECTORS <= sectors <= MAX_SECTORS:
        raise ValueError('USB image sector count is outside the supported range')
    try:
        mode = path.lstat().st_mode
    except FileNotFoundError:
        pass
    else:
        if not stat.S_ISREG(mode):
            raise ValueError('USB image output must be a regular file')
    # Truncate first so replacing a generated image cannot retain old tail
    # metadata. Extending a sparse file reserves capacity without filling it.
    with path.open('wb') as image:
        resize_sparse_image(image.fileno(), sectors * SECTOR_BYTES)
    write_gpt(path, (
        ('MANGROVE_ESP', ESP_GUID, 2048, 133119),
        ('MANGROVE_ROOT', LINUX_FILESYSTEM_GUID, 133120, 264191),
    ))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sectors', required=True, type=sector_count)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    try:
        create_image(args.output, args.sectors)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
