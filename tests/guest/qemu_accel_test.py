#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host regressions for native QEMU accelerator policy."""

import errno
import contextlib
import io
import sys
import unittest
from types import SimpleNamespace
from unittest.mock import patch

sys.dont_write_bytecode = True
import qemu_accel


class QemuAcceleratorTests(unittest.TestCase):
    @staticmethod
    def qemu_with_kvm(*_args, **_kwargs):
        return SimpleNamespace(returncode=0, stdout="kvm\ntcg\n", stderr="")

    def test_linux_defaults_to_kvm(self):
        self.assertEqual(qemu_accel.default_accel("linux"), "kvm")
        self.assertEqual(qemu_accel.default_accel("linux2"), "kvm")
        self.assertEqual(qemu_accel.resolve_default_accel(
            platform_name="linux"), ("kvm", ""))

    def test_linux_default_selection_fails_when_kvm_is_unavailable(self):
        diagnostic = io.StringIO()
        with patch.object(qemu_accel, "default_accel", return_value="kvm"), \
                patch.object(qemu_accel, "accel_error", return_value=
                             "KVM device is unavailable"):
            with contextlib.redirect_stderr(diagnostic):
                with self.assertRaises(SystemExit) as raised:
                    qemu_accel.select_default_accel("qemu-test")
        self.assertEqual(raised.exception.code, 2)
        self.assertIn("KVM device is unavailable", diagnostic.getvalue())
        self.assertNotIn("fallback", diagnostic.getvalue().lower())

    def test_hardware_acceleration_defaults_follow_host_and_guest_architecture(self):
        self.assertEqual(qemu_accel.default_accel("win32", "AMD64"), "whpx")
        self.assertEqual(qemu_accel.default_accel("darwin", "x86_64"), "hvf")
        self.assertEqual(qemu_accel.default_accel("darwin", "arm64"), "tcg")
        self.assertEqual(qemu_accel.default_accel("freebsd14", "x86_64"), "tcg")

    def test_tcg_does_not_require_kvm_device(self):
        def unexpected_open(*_):
            self.fail("TCG preflight must not access /dev/kvm")

        self.assertIsNone(qemu_accel.accel_error(
            "tcg", "linux", open_device=unexpected_open))

    def test_whpx_requires_windows_and_qemu_support(self):
        def supported(*_args, **_kwargs):
            return SimpleNamespace(returncode=0, stdout="tcg\nwhpx\n", stderr="")

        self.assertIsNone(qemu_accel.accel_error("whpx", "win32", qemu_runner=supported))
        self.assertIn("only on Windows", qemu_accel.accel_error(
            "whpx", "linux", qemu_runner=supported))

    def test_missing_whpx_fails_without_fallback(self):
        result = lambda *_args, **_kwargs: SimpleNamespace(
            returncode=0, stdout="tcg\n", stderr="")
        error = qemu_accel.accel_error("whpx", "win32", qemu_runner=result)
        self.assertIn("does not advertise WHPX", error)
        self.assertIn("No TCG fallback was attempted", error)

    def test_whpx_initialization_failure_is_not_hidden(self):
        supported = lambda *_args, **_kwargs: SimpleNamespace(
            returncode=0, stdout="tcg\nwhpx\n", stderr="")
        error = qemu_accel.accel_error(
            "whpx", "win32", qemu_runner=supported,
            probe=lambda *_args, **_kwargs: "WHPX feature disabled")
        self.assertIn("could not initialize it", error)
        self.assertIn("No TCG fallback was attempted", error)

    def test_hvf_requires_intel_mac_and_qemu_support(self):
        supported = lambda *_args, **_kwargs: SimpleNamespace(
            returncode=0, stdout="tcg\nhvf\n", stderr="")
        self.assertIsNone(qemu_accel.accel_error(
            "hvf", "darwin", machine="x86_64", qemu_runner=supported))
        self.assertIn("only on macOS", qemu_accel.accel_error(
            "hvf", "win32", machine="x86_64", qemu_runner=supported))
        self.assertIn("host architecture", qemu_accel.accel_error(
            "hvf", "darwin", machine="arm64", qemu_runner=supported))
        absent = lambda *_args, **_kwargs: SimpleNamespace(
            returncode=0, stdout="tcg\n", stderr="")
        self.assertIn("does not advertise HVF", qemu_accel.accel_error(
            "hvf", "darwin", machine="x86_64", qemu_runner=absent))

    def test_explicit_kvm_requires_linux(self):
        error = qemu_accel.accel_error("kvm", "darwin")
        self.assertIn("only on Linux", error)
        self.assertIn("--accel tcg", error)

    def test_linux_kvm_preflight_opens_and_closes_device(self):
        opened = []
        closed = []

        def fake_open(path, flags):
            opened.append((path, flags))
            return 41

        def fake_close(descriptor):
            closed.append(descriptor)

        self.assertIsNone(qemu_accel.accel_error(
            "kvm", "linux", open_device=fake_open, close_device=fake_close,
            qemu_runner=lambda *_args, **_kwargs: SimpleNamespace(
                returncode=0, stdout="kvm\ntcg\n", stderr="")))
        self.assertEqual(opened[0][0], "/dev/kvm")
        self.assertEqual(closed, [41])

    def test_missing_kvm_is_actionable_and_never_falls_back(self):
        def missing(*_):
            raise FileNotFoundError(errno.ENOENT, "No such file or directory")

        error = qemu_accel.accel_error(
            "kvm", "linux", open_device=missing,
            qemu_runner=self.qemu_with_kvm)
        self.assertIn("No TCG fallback was attempted", error)
        self.assertIn("KVM device permissions", error)
        self.assertIn("--accel tcg", error)

    def test_denied_kvm_access_is_actionable(self):
        def denied(*_):
            raise PermissionError(errno.EACCES, "Permission denied")

        error = qemu_accel.accel_error(
            "kvm", "linux", open_device=denied,
            qemu_runner=self.qemu_with_kvm)
        self.assertIn("cannot be opened read/write", error)
        self.assertIn("device permissions", error)

    def test_qemu_without_kvm_support_fails_without_fallback(self):
        error = qemu_accel.accel_error(
            "kvm", "linux",
            qemu_runner=lambda *_args, **_kwargs: SimpleNamespace(
                returncode=0, stdout="tcg\n", stderr=""))
        self.assertIn("does not advertise KVM", error)
        self.assertIn("No TCG fallback was attempted", error)


if __name__ == "__main__":
    unittest.main()
