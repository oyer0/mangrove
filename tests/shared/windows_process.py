#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Windows process helpers for intentional exception-based test controls."""
from contextlib import contextmanager
import os
import ntpath
from pathlib import Path
import re
import shutil
import subprocess
import sys
import threading
import time
import uuid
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
    repository = Path(shared_directory).resolve().parents[1]
    from windows_heap_leak import (has_test_marker, ntdll_symbol_available,
                                   scan_commands_file, summarize_scan,
                                   symbol_cache)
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
            self._mangrove_heap_run = None
            self._mangrove_heap_log = None
            self._mangrove_heap_result = None
            self._mangrove_heap_message = None
            self._mangrove_heap_pid_thread = None
            self._mangrove_heap_process_handle = None
            self._mangrove_communicating = False
            self._mangrove_heap_merged_output = kwargs.get("stderr") == subprocess.STDOUT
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
                loadable_library = any(
                    os.fsdecode(item) == "-shared" for item in args[1:])
                if is_native_gcc and has_output and has_c_source and not loadable_library:
                    compiler_environment = kwargs.get("env")
                    if compiler_environment is None:
                        compiler_environment = os.environ
                    heap_profile = (
                        compiler_environment.get("MANGROVE_WINDOWS_TEST_PROFILE") ==
                        "heap")
                    command = list(args)
                    if heap_profile:
                        sanitizer_flags = [item for item in command
                                           if os.fsdecode(item).startswith("-fsanitize=")]
                        preserve_asan = (
                            compiler_environment.get("MANGROVE_WINDOWS_PRESERVE_ASAN") == "1" or
                            any(os.fsdecode(item) == "-fsanitize=address"
                                for item in sanitizer_flags))
                        if not preserve_asan:
                            command = [
                                "-fsanitize=undefined"
                                if os.fsdecode(item).startswith("-fsanitize=")
                                else item for item in command]
                            if not sanitizer_flags:
                                command += ["-fsanitize=undefined",
                                            "-fno-sanitize-recover=all"]
                            if "-fno-sanitize-recover=all" not in command:
                                command.append("-fno-sanitize-recover=all")
                            command.append("-DMANGROVE_WINDOWS_HEAP_LEAK_CHECK")
                            command.append("-DMANGROVE_HOST_UBSAN_PROFILE=1")
                    command += ["-include", startup_header_argument(executable)]

                if not kwargs.get("shell") and isinstance(command, (list, tuple)) and command:
                    launch_environment = kwargs.get("env")
                    if launch_environment is None:
                        launch_environment = os.environ
                    target_name = os.fsdecode(command[0])
                    target_path = Path(target_name)
                    if not target_path.is_absolute():
                        target_path = Path(kwargs.get("cwd") or os.getcwd()) / target_path
                    if not target_path.is_file() and not any(
                            separator in target_name for separator in ("/", "\\")):
                        found = shutil.which(
                            target_name, path=launch_environment.get("PATH"))
                        if found:
                            target_path = Path(found)
                    if has_test_marker(target_path):
                        from windows_heap_leak import find_cdb

                        cdb = find_cdb(launch_environment)
                        symbols = symbol_cache(repository, launch_environment)
                        if not ntdll_symbol_available(symbols):
                            raise FileNotFoundError(
                                f"matching ntdll.pdb symbols are missing from {symbols}; "
                                "populate this local cache with symchk before running "
                                "the Windows heap profile")
                        configured_root = launch_environment.get(
                            "MANGROVE_WINDOWS_HEAP_LOG_DIR", "")
                        run_root = (Path(configured_root) if configured_root else
                                    repository / "build" / "windows-heap-runs")
                        if not run_root.is_absolute():
                            run_root = repository / run_root
                        run_root.mkdir(parents=True, exist_ok=True)
                        self._mangrove_heap_run = run_root / uuid.uuid4().hex
                        self._mangrove_heap_run.mkdir()
                        self._mangrove_heap_log = self._mangrove_heap_run / "cdb.log"
                        commands_file = self._mangrove_heap_run / "commands.txt"
                        scan_commands_file(commands_file)
                        command = [
                            str(cdb), "-noio", "-G", "-y", str(symbols),
                            "-logo", str(self._mangrove_heap_log), "-cf",
                            str(commands_file), *command]
            try:
                super().__init__(command, *positional, **kwargs)
            except OSError:
                if self._mangrove_heap_run is not None:
                    shutil.rmtree(self._mangrove_heap_run, ignore_errors=True)
                raise
            if self._mangrove_heap_log is not None:
                self._mangrove_heap_pid_thread = threading.Thread(
                    target=self._capture_heap_target_handle,
                    name="mangrove-heap-target", daemon=True)
                self._mangrove_heap_pid_thread.start()

        def _capture_heap_target_handle(self):
            import ctypes
            from ctypes import wintypes

            kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
            open_process = kernel32.OpenProcess
            open_process.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
            open_process.restype = wintypes.HANDLE
            query_limited_information = 0x1000
            synchronize = 0x00100000
            deadline = time.monotonic() + 30
            pattern = re.compile(r"(?m)^\(([0-9a-fA-F]+)\.[0-9a-fA-F]+\):")
            while time.monotonic() < deadline:
                try:
                    text = self._mangrove_heap_log.read_text(
                        encoding="utf-8", errors="replace")
                except OSError:
                    text = ""
                match = pattern.search(text)
                if match:
                    handle = open_process(
                        query_limited_information | synchronize, False,
                        int(match.group(1), 16))
                    if handle:
                        self._mangrove_heap_process_handle = handle
                        return
                if self.poll() is not None:
                    return
                time.sleep(.01)

        def _finish_heap_scan(self):
            if self._mangrove_heap_log is None or self._mangrove_heap_result is not None:
                return
            if self._mangrove_heap_pid_thread is not None:
                self._mangrove_heap_pid_thread.join(timeout=1)
            self._mangrove_heap_result = summarize_scan(self._mangrove_heap_log)
            state, detail = self._mangrove_heap_result
            if state == "clean":
                shutil.rmtree(self._mangrove_heap_run, ignore_errors=True)
                return
            self._mangrove_heap_message = (
                f"Windows heap reachability check {state}: {detail}; "
                f"debugger log: {self._mangrove_heap_log}")
            if self.returncode == 0:
                self.returncode = 1

        def _append_heap_diagnostic(self, output):
            if not self._mangrove_heap_message:
                return output
            message = self._mangrove_heap_message
            if output is None:
                self._mangrove_heap_message = None
                print(message, file=sys.stderr, flush=True)
                return output
            if isinstance(output, bytes):
                message = ("\n" + message + "\n").encode()
            else:
                message = "\n" + message + "\n"
            self._mangrove_heap_message = None
            return output + message

        def communicate(self, *positional, **kwargs):
            self._mangrove_communicating = True
            try:
                result = super().communicate(*positional, **kwargs)
            finally:
                self._mangrove_communicating = False
            self._finish_heap_scan()
            if self._mangrove_heap_message:
                stdout, stderr = result
                if self.stderr is not None:
                    result = (stdout, self._append_heap_diagnostic(stderr))
                elif self._mangrove_heap_merged_output:
                    result = (self._append_heap_diagnostic(stdout), stderr)
                else:
                    self._append_heap_diagnostic(None)
            return result

        def wait(self, *positional, **kwargs):
            status = super().wait(*positional, **kwargs)
            self._finish_heap_scan()
            if self._mangrove_heap_message and not self._mangrove_communicating:
                self._append_heap_diagnostic(None)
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
                resource_handle = self._mangrove_heap_process_handle
                if self._mangrove_heap_log is not None and not resource_handle:
                    resource_handle = 0
                if not resource_handle:
                    resource_handle = self._handle
                account_completed_child(
                    resource_handle)
                if self._mangrove_heap_process_handle:
                    import ctypes
                    ctypes.WinDLL("kernel32").CloseHandle(
                        self._mangrove_heap_process_handle)
                    self._mangrove_heap_process_handle = None
            return self.returncode

    # Keep Popen a class: asyncio.windows_utils subclasses it while importing
    # unittest.mock on Windows.
    subprocess.Popen = TestPopen
    subprocess._mangrove_test_policy = True
