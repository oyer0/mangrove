#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Return failure when a development image is currently open by another process."""

import ctypes
import os
import subprocess
import sys


def image_in_use(path):
    if os.name == "nt":
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        create_file = kernel32.CreateFileW
        create_file.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32,
                                ctypes.c_uint32, ctypes.c_void_p,
                                ctypes.c_uint32, ctypes.c_uint32,
                                ctypes.c_void_p]
        create_file.restype = ctypes.c_void_p
        # A zero-access handle can coexist with an active writer and therefore
        # does not qualify the image as unused. Request read access without
        # sharing so Windows reports a sharing violation for any open handle.
        handle = create_file(os.path.abspath(path), 0x80000000, 0, None,
                             3, 0x80, None)
        if handle == ctypes.c_void_p(-1).value:
            error = ctypes.get_last_error()
            if error in (32, 33):
                return True
            raise OSError(error, "could not check image sharing", path)
        kernel32.CloseHandle(ctypes.c_void_p(handle))
        return False

    try:
        result = subprocess.run(["lsof", "-t", path], stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, check=False)
    except FileNotFoundError as error:
        raise RuntimeError("lsof is required to check an existing image") from error
    return result.returncode == 0 and bool(result.stdout.strip())


def main():
    if len(sys.argv) != 2:
        print("usage: check_image_in_use.py IMAGE", file=sys.stderr)
        return 2
    try:
        if image_in_use(sys.argv[1]):
            print("development disk is open by another process", file=sys.stderr)
            return 1
    except (OSError, RuntimeError) as error:
        print(str(error), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
