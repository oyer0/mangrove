#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Select a native-pixel VGA mode for interactive Linux QEMU sessions."""

import argparse
import os
import re
import shutil
import subprocess

FALLBACK_RESOLUTION = "1920x1080"
MUTTER_DESTINATION = "org.gnome.Mutter.DisplayConfig"
MUTTER_OBJECT = "/org/gnome/Mutter/DisplayConfig"
MUTTER_METHOD = "org.gnome.Mutter.DisplayConfig.GetCurrentState"


def valid_resolution(value):
    match = re.fullmatch(r"([1-9][0-9]{2,4})x([1-9][0-9]{2,4})", value)
    if match is None:
        raise ValueError("resolution must use WIDTHxHEIGHT, for example 1920x1080")
    width, height = map(int, match.groups())
    if width > 8192 or height > 8192:
        raise ValueError("resolution dimensions must not exceed 8192 pixels")
    return width, height


def mutter_primary_resolution(reply):
    """Read the active physical mode on GNOME's primary logical monitor."""
    primary = re.search(
        r"\(\s*-?\d+,\s*-?\d+,\s*[^,]+,\s*(?:uint32\s+)?\d+,\s*"
        r"true,\s*\[\('([^']+)'", reply)
    if primary is None:
        return None

    monitor_headers = list(re.finditer(r"\(\('([^']+)'", reply))
    for index, header in enumerate(monitor_headers):
        if header.group(1) != primary.group(1):
            continue
        end = monitor_headers[index + 1].start() if index + 1 < len(monitor_headers) else len(reply)
        monitor = reply[header.start():end]
        current = re.search(
            r"\('([^']+)',\s*([1-9][0-9]*),\s*([1-9][0-9]*),"
            r"[^,]+,\s*[^,]+,\s*\[[^\]]*\],\s*\{[^}]*'is-current': <true>[^}]*\}\)",
            monitor)
        if current is not None:
            return f"{current.group(2)}x{current.group(3)}"
        return None
    return None


def detect_mutter_resolution():
    gdbus = shutil.which("gdbus")
    if gdbus is None:
        return None
    try:
        reply = subprocess.check_output(
            [gdbus, "call", "--session", "--dest", MUTTER_DESTINATION,
             "--object-path", MUTTER_OBJECT, "--method", MUTTER_METHOD],
            text=True, stderr=subprocess.DEVNULL, timeout=2)
    except (OSError, subprocess.SubprocessError):
        return None
    return mutter_primary_resolution(reply)


def detect_xrandr_resolution():
    xrandr = shutil.which("xrandr")
    if xrandr is None:
        return None
    try:
        output = subprocess.check_output(
            [xrandr, "--current"], text=True, stderr=subprocess.DEVNULL, timeout=2)
    except (OSError, subprocess.SubprocessError):
        return None
    for line in output.splitlines():
        match = re.search(r"\bconnected primary ([1-9][0-9]*x[1-9][0-9]*)\b", line)
        if match:
            return match.group(1)
    return None


def detect_resolution():
    if (os.environ.get("XDG_SESSION_TYPE") == "wayland" or
            os.environ.get("WAYLAND_DISPLAY")):
        return detect_mutter_resolution() or FALLBACK_RESOLUTION
    resolution = detect_xrandr_resolution()
    return resolution or FALLBACK_RESOLUTION


def device_arguments(resolution):
    width, height = valid_resolution(resolution)
    return (f"-device VGA,xres={width},yres={height},"
            f"xmax={width},ymax={height}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--resolution", action="store_true",
                        help="print the detected native resolution or fallback")
    parser.add_argument("--device-args", metavar="WIDTHxHEIGHT",
                        help="print QEMU VGA arguments for a resolution")
    args = parser.parse_args()
    if args.device_args is not None:
        print(device_arguments(args.device_args))
    else:
        print(detect_resolution())
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except ValueError as error:
        raise SystemExit(str(error))
