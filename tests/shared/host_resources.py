#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Process resource counters with native POSIX behavior and Windows parity."""

import os
from types import SimpleNamespace


if os.name == "nt":
    import ctypes
    import threading
    from ctypes import wintypes

    RUSAGE_SELF = 0
    RUSAGE_CHILDREN = -1

    class _FileTime(ctypes.Structure):
        _fields_ = [("low", wintypes.DWORD), ("high", wintypes.DWORD)]

    class _MemoryCounters(ctypes.Structure):
        _fields_ = [
            ("cb", wintypes.DWORD),
            ("PageFaultCount", wintypes.DWORD),
            ("PeakWorkingSetSize", ctypes.c_size_t),
            ("WorkingSetSize", ctypes.c_size_t),
            ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
            ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
            ("PagefileUsage", ctypes.c_size_t),
            ("PeakPagefileUsage", ctypes.c_size_t),
        ]

    _kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _psapi = ctypes.WinDLL("psapi", use_last_error=True)
    _get_process_times = _kernel32.GetProcessTimes
    _get_process_times.argtypes = [
        wintypes.HANDLE, ctypes.POINTER(_FileTime), ctypes.POINTER(_FileTime),
        ctypes.POINTER(_FileTime), ctypes.POINTER(_FileTime),
    ]
    _get_process_times.restype = wintypes.BOOL
    _get_current_process = _kernel32.GetCurrentProcess
    _get_current_process.restype = wintypes.HANDLE
    _get_memory_info = _psapi.GetProcessMemoryInfo
    _get_memory_info.argtypes = [
        wintypes.HANDLE, ctypes.POINTER(_MemoryCounters), wintypes.DWORD,
    ]
    _get_memory_info.restype = wintypes.BOOL

    _usage_lock = threading.Lock()
    _children_user_seconds = 0.0
    _children_system_seconds = 0.0
    _children_maxrss_kib = 0
    _children_error = None

    def _seconds(file_time):
        ticks = (file_time.high << 32) | file_time.low
        return ticks / 10_000_000

    def _process_handle(value):
        # subprocess.Popen._handle is a _winapi.Handle instance on supported
        # CPython versions. Passing the integer value keeps ctypes independent
        # of that private wrapper type.
        return wintypes.HANDLE(int(value))

    def account_completed_child(process_handle):
        """Add one already-waited child to the Windows RUSAGE_CHILDREN total.

        Called once by the shared Popen.wait override. Query failures are kept
        and surfaced by getrusage(RUSAGE_CHILDREN), so they never replace or
        alter the child's real wait status.
        """
        global _children_user_seconds, _children_system_seconds
        global _children_maxrss_kib, _children_error

        try:
            handle = _process_handle(process_handle)
            creation, exit_time = _FileTime(), _FileTime()
            kernel, user = _FileTime(), _FileTime()
            if not _get_process_times(handle, ctypes.byref(creation),
                                      ctypes.byref(exit_time),
                                      ctypes.byref(kernel), ctypes.byref(user)):
                raise ctypes.WinError(ctypes.get_last_error())
            counters = _MemoryCounters()
            counters.cb = ctypes.sizeof(counters)
            if not _get_memory_info(handle, ctypes.byref(counters), counters.cb):
                raise ctypes.WinError(ctypes.get_last_error())
        except (OSError, TypeError, ValueError, OverflowError) as error:
            with _usage_lock:
                if _children_error is None:
                    _children_error = error
            return

        with _usage_lock:
            _children_user_seconds += _seconds(user)
            _children_system_seconds += _seconds(kernel)
            _children_maxrss_kib = max(
                _children_maxrss_kib,
                counters.PeakWorkingSetSize // 1024)

    def getrusage(who):
        if who == RUSAGE_SELF:
            handle = _get_current_process()
            creation, exit_time = _FileTime(), _FileTime()
            kernel, user = _FileTime(), _FileTime()
            if not _get_process_times(handle, ctypes.byref(creation),
                                      ctypes.byref(exit_time),
                                      ctypes.byref(kernel), ctypes.byref(user)):
                raise ctypes.WinError(ctypes.get_last_error())
            counters = _MemoryCounters()
            counters.cb = ctypes.sizeof(counters)
            if not _get_memory_info(handle, ctypes.byref(counters), counters.cb):
                raise ctypes.WinError(ctypes.get_last_error())
            return SimpleNamespace(
                ru_utime=_seconds(user), ru_stime=_seconds(kernel),
                ru_maxrss=counters.PeakWorkingSetSize // 1024)

        if who == RUSAGE_CHILDREN:
            with _usage_lock:
                if _children_error is not None:
                    raise OSError(
                        getattr(_children_error, "winerror", None) or
                        getattr(_children_error, "errno", None) or 1,
                        "could not account for a completed child process") from _children_error
                return SimpleNamespace(
                    ru_utime=_children_user_seconds,
                    ru_stime=_children_system_seconds,
                    ru_maxrss=_children_maxrss_kib)

        raise ValueError("who must be RUSAGE_SELF or RUSAGE_CHILDREN")

else:
    import resource as _resource

    RUSAGE_SELF = _resource.RUSAGE_SELF
    RUSAGE_CHILDREN = _resource.RUSAGE_CHILDREN

    def account_completed_child(process_handle):
        """POSIX resource accounting is performed by the operating system."""
        del process_handle

    def getrusage(who):
        return _resource.getrusage(who)


__all__ = ["RUSAGE_SELF", "RUSAGE_CHILDREN", "getrusage",
           "account_completed_child"]
