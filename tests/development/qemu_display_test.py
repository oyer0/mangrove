#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host-only checks for interactive QEMU display mode selection."""

import os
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


if __name__ == "__main__":
    test_mutter_primary_mode_uses_pixel_dimensions()
    test_mutter_requires_primary_and_current_mode()
    test_xrandr_uses_primary_connected_geometry()
    test_wayland_prefers_mutter_and_falls_back_safely()
    test_x11_uses_primary_mode_and_has_a_fallback()
    test_resolution_override_arguments_and_bounds()
    print("QEMU display host selection: PASS")
