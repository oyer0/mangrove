#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Windows process helpers for intentional exception-based test controls."""
from contextlib import contextmanager
import os
import ntpath
import subprocess
import threading
from functools import partial


def enable_process_error_dialog_suppression():
    """Suppress native Windows fault dialogs in this process and its children.

    The returned state can be passed to restore_process_error_dialog_state
    when a short-lived context is needed. Test interpreter startup uses this
    without restoring it so every child launched by the test inherits the
    same process-local policy.
    """
    if os.name != "nt":
        return None

    import ctypes

    sem_fail_critical_errors = 0x0001
    sem_no_gp_fault_error_box = 0x0002
    sem_no_open_file_error_box = 0x8000
    mode = (sem_fail_critical_errors | sem_no_gp_fault_error_box |
            sem_no_open_file_error_box)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    get_error_mode = kernel32.GetErrorMode
    get_error_mode.argtypes = []
    get_error_mode.restype = ctypes.c_uint
    set_error_mode = kernel32.SetErrorMode
    set_error_mode.argtypes = [ctypes.c_uint]
    set_error_mode.restype = ctypes.c_uint

    previous = get_error_mode()
    set_error_mode(previous | mode)
    restore = [partial(set_error_mode, previous)]

    wer_get = kernel32.WerGetFlags
    wer_get.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong)]
    wer_get.restype = ctypes.c_long
    wer_set = kernel32.WerSetFlags
    wer_set.argtypes = [ctypes.c_ulong]
    wer_set.restype = ctypes.c_long
    previous_wer = ctypes.c_ulong()
    # GetCurrentProcess is the pseudo handle -1.
    if wer_get(-1, ctypes.byref(previous_wer)) == 0:
        no_ui = (previous_wer.value & ~0x10) | 0x20
        if wer_set(no_ui) == 0:
            restore.append(partial(wer_set, previous_wer.value))

    get_module = kernel32.GetModuleHandleW
    get_module.argtypes = [ctypes.c_wchar_p]
    get_module.restype = ctypes.c_void_p
    for name in ("ucrtbase.dll", "msvcrt.dll"):
        handle = get_module(name)
        if not handle:
            continue
        crt = ctypes.CDLL(name, handle=handle)
        set_crt_mode = getattr(crt, "_set_error_mode", None)
        if set_crt_mode is not None:
            restore.append(partial(set_crt_mode, set_crt_mode(1)))  # _OUT_TO_STDERR
        set_abort_behavior = getattr(crt, "_set_abort_behavior", None)
        if set_abort_behavior is not None:
            set_abort_behavior.argtypes = [ctypes.c_uint, ctypes.c_uint]
            set_abort_behavior.restype = ctypes.c_uint
            report_fault = 0x2  # _CALL_REPORTFAULT
            old = set_abort_behavior(0, report_fault)
            restore.append(partial(set_abort_behavior, old, report_fault))
    return restore


def restore_process_error_dialog_state(state):
    """Restore process-local settings returned by the enable function."""
    for restore in reversed(state or ()):
        restore()


@contextmanager
def suppress_error_dialogs():
    """Apply noninteractive crash reporting to this process and its children."""
    state = enable_process_error_dialog_suppression()
    try:
        yield
    finally:
        restore_process_error_dialog_state(state)


def run_without_error_dialogs(command, **kwargs):
    """Run a child with process-local Windows crash-dialog suppression."""
    if os.name != "nt":
        return subprocess.run(command, **kwargs)
    with suppress_error_dialogs():
        flags = kwargs.pop("creationflags", 0) | 0x08000000  # CREATE_NO_WINDOW
        return subprocess.run(command, creationflags=flags, **kwargs)


def install_test_process_policy(shared_directory):
    """Apply unattended launch policy to host tests and their GCC-built tools.

    Host tests frequently compile and launch focused executables from Python.
    Installing the hook once at interpreter startup keeps those descendants
    under the same process-local error policy as Make-launched tests.
    """
    if os.name != "nt" or getattr(subprocess, "_mangrove_test_policy", False):
        return

    enable_process_error_dialog_suppression()
    original_popen = subprocess.Popen
    startup_header = os.path.abspath(os.path.join(
        shared_directory, "windows_test_startup.h"))
    def startup_header_argument(executable):
        # MSYS2's /usr/bin GCC expects its POSIX drive notation when Python
        # launches it directly. MinGW-hosted GCC expects a native drive path.
        compiler_directory = ntpath.normcase(ntpath.dirname(
            os.path.abspath(executable)))
        if compiler_directory.endswith(ntpath.normcase("\\usr\\bin")):
            drive, tail = ntpath.splitdrive(startup_header)
            if drive:
                return "/" + drive[0].lower() + tail.replace("\\", "/")
        return startup_header.replace("\\", "/")

    class TestPopen(original_popen):
        def __init__(self, args, *positional, **kwargs):
            self._mangrove_resource_accounted = False
            self._mangrove_resource_lock = threading.Lock()
            command = args
            if isinstance(args, (list, tuple)) and args:
                executable = os.fsdecode(args[0])
                basename = ntpath.basename(executable).lower()
                selected = os.environ.get("MANGROVE_SANITIZER_CC")
                is_native_gcc = basename in ("gcc", "gcc.exe", "cc", "cc.exe")
                if selected:
                    is_native_gcc |= (ntpath.normcase(os.path.abspath(executable)) ==
                                      ntpath.normcase(os.path.abspath(selected)))
                has_output = "-o" in args
                has_c_source = any(
                    os.fsdecode(item).lower().endswith((".c", ".i"))
                    for item in args[1:]
                    if isinstance(item, (str, bytes, os.PathLike)))
                if is_native_gcc and has_output and has_c_source:
                    command = list(args) + [
                        "-include", startup_header_argument(executable)]
            super().__init__(command, *positional, **kwargs)

        def wait(self, *positional, **kwargs):
            status = super().wait(*positional, **kwargs)
            account = False
            if status is not None:
                with self._mangrove_resource_lock:
                    if not self._mangrove_resource_accounted:
                        self._mangrove_resource_accounted = True
                        account = True
            if account:
                # POSIX RUSAGE_CHILDREN grows when a terminated child is
                # waited for. Account at the same boundary, once per process;
                # repeated wait()/communicate() calls must not double-count.
                from host_resources import account_completed_child
                account_completed_child(self._handle)
            return status

    # Keep Popen a class: asyncio.windows_utils subclasses it while importing
    # unittest.mock on Windows.
    subprocess.Popen = TestPopen
    subprocess._mangrove_test_policy = True
