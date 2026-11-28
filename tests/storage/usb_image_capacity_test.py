#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Capacity validation and sparse-file creation without physical devices."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
TOOL = ROOT / 'tools/create_usb_image_file.py'
spec = importlib.util.spec_from_file_location('usb_image_file', TOOL)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def windows_allocated_bytes(path, size):
    import ctypes
    from ctypes import wintypes

    class AllocatedRange(ctypes.Structure):
        _fields_ = [('offset', ctypes.c_longlong),
                    ('length', ctypes.c_longlong)]

    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    create_file = kernel32.CreateFileW
    create_file.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                            wintypes.LPVOID, wintypes.DWORD, wintypes.DWORD,
                            wintypes.HANDLE)
    create_file.restype = wintypes.HANDLE
    device_io_control = kernel32.DeviceIoControl
    device_io_control.argtypes = (
        wintypes.HANDLE, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
        wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
        wintypes.LPVOID)
    device_io_control.restype = wintypes.BOOL
    close_handle = kernel32.CloseHandle
    close_handle.argtypes = (wintypes.HANDLE,)
    close_handle.restype = wintypes.BOOL

    handle = create_file(str(path), 0x80000000, 0x7, None, 3, 0, None)
    if handle == wintypes.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        query = AllocatedRange(0, size)
        ranges = (AllocatedRange * 256)()
        returned = wintypes.DWORD()
        fsctl_query_allocated_ranges = 0x000940cf
        if not device_io_control(
                handle, fsctl_query_allocated_ranges, ctypes.byref(query),
                ctypes.sizeof(query), ctypes.byref(ranges),
                ctypes.sizeof(ranges), ctypes.byref(returned), None):
            raise ctypes.WinError(ctypes.get_last_error())
        if returned.value % ctypes.sizeof(AllocatedRange):
            raise AssertionError('Windows returned a partial allocated range')
        count = returned.value // ctypes.sizeof(AllocatedRange)
        return sum(ranges[index].length for index in range(count))
    finally:
        if not close_handle(handle):
            raise ctypes.WinError(ctypes.get_last_error())

with tempfile.TemporaryDirectory(prefix='mangrove-usb-capacity-') as tmp:
    output = Path(tmp) / 'disk.img'
    for invalid in ('0', '-1', '264224', '1.5', 'abc', '0x12345',
                    str(module.MAX_SECTORS + 1)):
        output.write_bytes(b'preserve')
        result = subprocess.run([sys.executable, str(TOOL), '--sectors', invalid,
                                 str(output)], capture_output=True, text=True)
        assert result.returncode != 0 and output.read_bytes() == b'preserve', invalid
    for sectors in (module.MIN_SECTORS, 30629376):
        with output.open('wb') as image:
            image.seek(sectors * 512 - 512)
            image.write(b'stale GPT' + bytes(503))
        module.create_image(output, sectors)
        assert output.stat().st_size == sectors * 512
        with output.open('rb') as image:
            mbr = image.read(512)
            assert mbr[510:512] == b'\x55\xaa' and mbr[450] == 0xee
            assert image.read(512)[:8] == b'EFI PART'
            image.seek(-512, 2)
            assert image.read(8) == b'EFI PART'
        # The virtual disk must stay sparse even at capacities larger than RAM.
        if os.name == 'nt':
            import ctypes
            from ctypes import wintypes
            kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
            get_attributes = kernel32.GetFileAttributesW
            get_attributes.argtypes = (wintypes.LPCWSTR,)
            get_attributes.restype = wintypes.DWORD
            attributes = get_attributes(str(output))
            assert attributes != 0xffffffff and attributes & 0x200
            allocated = windows_allocated_bytes(output, output.stat().st_size)
        else:
            allocated = output.stat().st_blocks * 512
        assert allocated < output.stat().st_size
    output.unlink()
    if os.name == 'nt':
        # Symlink creation may require Developer Mode or extra privileges.
        # A directory is a guaranteed non-regular output on every Windows
        # account; reparse-point safety itself is covered by junction tests.
        output.mkdir()
    else:
        output.symlink_to(Path(tmp) / 'missing-target')
    result = subprocess.run([sys.executable, str(TOOL), '--sectors', '264225',
                             str(output)], capture_output=True, text=True)
    assert result.returncode != 0
    if os.name == 'nt':
        assert output.is_dir()
    else:
        assert not output.resolve().exists()
print('PASS: compact/physical capacities, sparse tail, invalid sizes preserve output, nonregular output rejected')
