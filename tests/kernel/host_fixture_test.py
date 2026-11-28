#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host-fixture cleanup covers failure, interruption, bounds and concurrency."""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/shared"))
import artifact_lifecycle
from host_fixture import HostFixture


class FixtureTests(unittest.TestCase):
    @staticmethod
    def wait_process_exit(pid, timeout=5):
        import ctypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        open_process = kernel32.OpenProcess
        open_process.argtypes = [ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
        open_process.restype = ctypes.c_void_p
        wait = kernel32.WaitForSingleObject
        wait.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        wait.restype = ctypes.c_ulong
        close = kernel32.CloseHandle
        close.argtypes = [ctypes.c_void_p]
        close.restype = ctypes.c_int
        handle = open_process(0x00100000, False, pid)  # SYNCHRONIZE
        if not handle:
            error = ctypes.get_last_error()
            if error == 87:  # ERROR_INVALID_PARAMETER for a departed process
                return True
            raise ctypes.WinError(error)
        try:
            return wait(handle, int(timeout * 1000)) == 0  # WAIT_OBJECT_0
        finally:
            close(handle)

    def test_compiler_temp_root(self):
        with HostFixture("compiler-temp") as fixture:
            environment = dict(os.environ)
            environment.pop("TMPDIR", None)
            result = fixture.run([sys.executable, "-c",
                "import os;print(os.environ['TMPDIR'])"], env=environment)
            self.assertEqual(result.stdout.splitlines()[-1], str(fixture.path))
            environment["TMPDIR"] = str(fixture.path / "missing")
            with self.assertRaisesRegex(ValueError, "configured TMPDIR"):
                fixture.run([sys.executable, "-c", "raise SystemExit(99)"],
                            env=environment)

    def test_owned_lifetimes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with patch.object(artifact_lifecycle, "ROOT", root), \
                 patch.dict(os.environ, {"TMPDIR": str(root / "scratch")}):
                with HostFixture("success") as first, HostFixture("parallel") as second:
                    self.assertNotEqual(first.path, second.path)
                    first.run([sys.executable, "-c", "print('ok')"])
                    first_path, second_path = first.path, second.path
                self.assertFalse(first_path.exists())
                self.assertFalse(second_path.exists())
                cases = [
                    ("failure", "raise SystemExit(3)", subprocess.CalledProcessError),
                    ("deadline", "import time; time.sleep(60)", subprocess.TimeoutExpired),
                ]
                if os.name != "nt":
                    cases.append(("interrupt",
                                  "import os,signal;os.kill(os.getppid(),signal.SIGINT)",
                                  KeyboardInterrupt))
                for name, command, exception in cases:
                    with self.assertRaises(exception):
                        with HostFixture(name) as fixture:
                            path = fixture.path
                            (path / "fixture.c").write_text("source evidence\n")
                            fixture.run([sys.executable, "-c", command], timeout=.3)
                    self.assertFalse(path.exists())
                failures = list((root / "build/test-failures").glob("*/fixture.source.txt"))
                expected_failures = 2 if os.name == "nt" else 3
                self.assertEqual(len(failures), expected_failures)
                self.assertEqual(list((root / "scratch").iterdir()), [])

    @unittest.skipUnless(os.name == "nt", "Windows process-job control")
    def test_interrupt_reaps_owned_process_tree(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            original_wait = subprocess.Popen.wait
            pids = []

            def interrupt_wait(process, timeout=None):
                if not pids:
                    deadline = time.monotonic() + 5
                    while not ready.is_file() and time.monotonic() < deadline:
                        time.sleep(.01)
                    if not ready.is_file():
                        raise AssertionError("owned process tree did not reach its ready marker")
                    pids.extend(int(value) for value in ready.read_text().split())
                    raise KeyboardInterrupt
                return original_wait(process, timeout=timeout)

            with patch.object(artifact_lifecycle, "ROOT", root), \
                 patch.dict(os.environ, {"TMPDIR": str(root / "scratch")}), \
                 patch.object(subprocess.Popen, "wait", interrupt_wait), \
                 self.assertRaises(KeyboardInterrupt):
                with HostFixture("interrupt-tree") as fixture:
                    path = fixture.path
                    ready = path / "processes.txt"
                    pending = ready.with_suffix(".tmp")
                    (path / "fixture.c").write_text("source evidence\n")
                    parent = (
                        "import os,pathlib,subprocess,sys,time; "
                        "child=subprocess.Popen([sys.executable,'-c','import time; time.sleep(60)']); "
                        f"pending=pathlib.Path({str(pending)!r}); "
                        "pending.write_text(str(os.getpid())+' '+str(child.pid)); "
                        f"pending.replace({str(ready)!r}); "
                        "time.sleep(60)"
                    )
                    fixture.run([sys.executable, "-c", parent], timeout=30)
            self.assertEqual(len(pids), 2)
            for pid in pids:
                self.assertTrue(self.wait_process_exit(pid),
                                f"Windows-owned process {pid} survived interruption")
            self.assertFalse(path.exists())
            failures = list((root / "build/test-failures").glob("*/fixture.source.txt"))
            self.assertEqual(len(failures), 1)
            self.assertEqual(failures[0].read_text(), "source evidence\n")
            self.assertEqual(list((root / "scratch").iterdir()), [])


if __name__ == "__main__":
    unittest.main()
