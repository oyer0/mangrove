#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host-only checks for interactive QEMU display mode selection."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

import qemu_display


def test_mutter_primary_mode_uses_pixel_dimensions():
    reply = """(uint32 1, [
      (('HDMI-1', 'Vendor', 'External', 'serial'), [
        ('2560x1440@60', 2560, 1440, 60.0, 1.0, [1.0], {'is-current': <true>})
      ], {}),
      (('eDP-1', 'Vendor', 'Panel', 'serial'), [
        ('1920x1080@60', 1920, 1080, 60.0, 1.0, [1.0, 1.25], {'is-current': <true>})
      ], {})
    ], [(1920, 0, 1.25, uint32 0, true, [('eDP-1', 'Vendor', 'Panel', 'serial')], {}),
        (0, 0, 1.0, uint32 0, false, [('HDMI-1', 'Vendor', 'External', 'serial')], {})], {})"""
    assert qemu_display.mutter_primary_resolution(reply) == "1920x1080"


def test_mutter_requires_primary_and_current_mode():
    assert qemu_display.mutter_primary_resolution("no displays") is None
    reply = """[(('eDP-1', 'Vendor', 'Panel', 'serial'), [
      ('1920x1080@60', 1920, 1080, 60.0, 1.0, [1.0], {})
    ], {})], [(0, 0, 1.0, uint32 0, true, [('eDP-1', 'Vendor', 'Panel', 'serial')], {})]"""
    assert qemu_display.mutter_primary_resolution(reply) is None


def test_xrandr_uses_primary_connected_geometry():
    output = """Screen 0: minimum 320 x 200, current 1920 x 1080
DP-1 connected 1920x1080+0+0
HDMI-1 connected primary 2560x1440+1920+0
"""
    with patch.object(qemu_display.shutil, "which", return_value="xrandr"), \
            patch.object(qemu_display.subprocess, "check_output", return_value=output):
        assert qemu_display.detect_xrandr_resolution() == "2560x1440"


def test_wayland_prefers_mutter_and_falls_back_safely():
    with patch.dict(os.environ, {"XDG_SESSION_TYPE": "wayland"}), \
            patch.object(qemu_display, "detect_mutter_resolution", return_value="1920x1080"), \
            patch.object(qemu_display, "detect_xrandr_resolution",
                         side_effect=AssertionError("Mutter resolution should be preferred")):
        assert qemu_display.detect_resolution() == "1920x1080"

    with patch.dict(os.environ, {"XDG_SESSION_TYPE": "wayland"}), \
            patch.object(qemu_display, "detect_mutter_resolution", return_value=None), \
            patch.object(qemu_display, "detect_xrandr_resolution",
                         side_effect=AssertionError("XWayland geometry is not native mode")):
        assert qemu_display.detect_resolution() == "1920x1080"

    with patch.dict(os.environ, {"XDG_SESSION_TYPE": "", "WAYLAND_DISPLAY": "wayland-0"}), \
            patch.object(qemu_display, "detect_mutter_resolution", return_value="2560x1440"), \
            patch.object(qemu_display, "detect_xrandr_resolution",
                         side_effect=AssertionError("Wayland should query Mutter")):
        assert qemu_display.detect_resolution() == "2560x1440"


def test_x11_uses_primary_mode_and_has_a_fallback():
    with patch.dict(os.environ, {"XDG_SESSION_TYPE": "x11"}, clear=True), \
            patch.object(qemu_display, "detect_mutter_resolution",
                         side_effect=AssertionError("X11 should not query Mutter")), \
            patch.object(qemu_display, "detect_xrandr_resolution",
                         return_value="2560x1440"):
        assert qemu_display.detect_resolution() == "2560x1440"

    with patch.dict(os.environ, {"XDG_SESSION_TYPE": "x11"}, clear=True), \
            patch.object(qemu_display, "detect_xrandr_resolution", return_value=None):
        assert qemu_display.detect_resolution() == "1920x1080"


def test_resolution_override_arguments_and_bounds():
    assert qemu_display.device_arguments("1600x900") == \
        "-device VGA,xres=1600,yres=900,xmax=1600,ymax=900"
    for invalid in ("1920", "0x1080", "1920x1080;", "8193x1080"):
        try:
            qemu_display.device_arguments(invalid)
        except ValueError:
            continue
        raise AssertionError(f"invalid resolution accepted: {invalid}")


def test_make_limits_display_setup_to_interactive_goals(make):
    if not sys.platform.startswith("linux"):
        return
    root = Path(__file__).resolve().parents[2]
    env = {key: value for key, value in os.environ.items()
           if key not in ("MAKEFLAGS", "MAKEOVERRIDES", "MFLAGS",
                          "QEMU_RESOLUTION", "WAYLAND_DISPLAY")}
    env["XDG_SESSION_TYPE"] = "x11"
    with tempfile.TemporaryDirectory(prefix="mangrove-qemu-display-") as work:
        probe = Path(work) / "xrandr"
        marker = Path(work) / "probe.log"
        probe.write_text('#!/bin/sh\nprintf x >> "$MANGROVE_DISPLAY_PROBE"\n'
                         'echo "HDMI-1 connected primary 1600x900+0+0"\n')
        probe.chmod(0o700)
        env["PATH"] = os.pathsep.join((work, env["PATH"]))
        env["MANGROVE_DISPLAY_PROBE"] = str(marker)

        def dry_run(goal, override=None):
            args = [make, "--no-print-directory", "-n", "QEMU_ACCEL=tcg"]
            for dependency in ("check-qemu-deps", "qemu-warning", "dev-image",
                               "fresh-dev-image", "binaries", "test-guest"):
                args += ["-o", dependency]
            current = dict(env)
            if override is not None:
                current["QEMU_RESOLUTION"] = override
            return subprocess.run([*args, goal], cwd=root, env=current,
                                  text=True, capture_output=True, timeout=15)

        for goal in ("help", "binaries", "test-guest"):
            for override in (None, "invalid"):
                result = dry_run(goal, override)
                assert result.returncode == 0, result.stderr
        assert not marker.exists()

        for goal in ("run", "run-usb", "fresh-run", "diagnose-reed-input"):
            result = dry_run(goal, "1280x720")
            assert result.returncode == 0, result.stderr
            assert "VGA,xres=1280,yres=720" in result.stdout, result.stdout
            assert "opt/mangrove/gop-resolution,string=1280x720" in result.stdout
        result = dry_run("run", "invalid")
        assert result.returncode != 0 and "Invalid QEMU_RESOLUTION" in result.stderr
        assert not marker.exists()

        result = dry_run("run")
        assert result.returncode == 0, result.stderr
        assert "VGA,xres=1600,yres=900" in result.stdout, result.stdout
        assert "opt/mangrove/gop-resolution,string=1600x900" in result.stdout
        assert marker.read_text() == "x"


if __name__ == "__main__":
    test_mutter_primary_mode_uses_pixel_dimensions()
    test_mutter_requires_primary_and_current_mode()
    test_xrandr_uses_primary_connected_geometry()
    test_wayland_prefers_mutter_and_falls_back_safely()
    test_x11_uses_primary_mode_and_has_a_fallback()
    test_resolution_override_arguments_and_bounds()
    test_make_limits_display_setup_to_interactive_goals(sys.argv[1] if len(sys.argv) > 1 else "make")
    print("QEMU display host selection: PASS")
