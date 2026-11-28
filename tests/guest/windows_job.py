#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Start and reap a Windows process tree through a kill-on-close job."""

import ctypes
from ctypes import wintypes
import struct
import subprocess
import time
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "shared"))
from windows_process import suppress_error_dialogs

_kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
_CREATE_SUSPENDED = 0x00000004
_CREATE_NEW_PROCESS_GROUP = 0x00000200
_JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x00002000
_JOB_OBJECT_EXTENDED_LIMIT_INFORMATION = 9
_JOB_OBJECT_BASIC_ACCOUNTING_INFORMATION = 1
_JOB_OBJECT_BASIC_PROCESS_ID_LIST = 3
_TH32CS_SNAPTHREAD = 0x00000004
_THREAD_SUSPEND_RESUME = 0x0002
_SYNCHRONIZE = 0x00100000
_WAIT_OBJECT_0 = 0
_WAIT_TIMEOUT = 0x00000102


class _BasicLimitInformation(ctypes.Structure):
    _fields_ = [("PerProcessUserTimeLimit", ctypes.c_longlong),
                ("PerJobUserTimeLimit", ctypes.c_longlong),
                ("LimitFlags", wintypes.DWORD),
                ("MinimumWorkingSetSize", ctypes.c_size_t),
                ("MaximumWorkingSetSize", ctypes.c_size_t),
                ("ActiveProcessLimit", wintypes.DWORD),
                ("Affinity", ctypes.c_size_t),
                ("PriorityClass", wintypes.DWORD),
                ("SchedulingClass", wintypes.DWORD)]


class _IoCounters(ctypes.Structure):
    _fields_ = [(name, ctypes.c_ulonglong) for name in
                ("ReadOperationCount", "WriteOperationCount", "OtherOperationCount",
                 "ReadTransferCount", "WriteTransferCount", "OtherTransferCount")]


class _ExtendedLimitInformation(ctypes.Structure):
    _fields_ = [("BasicLimitInformation", _BasicLimitInformation),
                ("IoInfo", _IoCounters),
                ("ProcessMemoryLimit", ctypes.c_size_t),
                ("JobMemoryLimit", ctypes.c_size_t),
                ("PeakProcessMemoryUsed", ctypes.c_size_t),
                ("PeakJobMemoryUsed", ctypes.c_size_t)]


class _BasicAccountingInformation(ctypes.Structure):
    _fields_ = [("TotalUserTime", ctypes.c_longlong),
                ("TotalKernelTime", ctypes.c_longlong),
                ("ThisPeriodTotalUserTime", ctypes.c_longlong),
                ("ThisPeriodTotalKernelTime", ctypes.c_longlong),
                ("TotalPageFaultCount", wintypes.DWORD),
                ("TotalProcesses", wintypes.DWORD),
                ("ActiveProcesses", wintypes.DWORD),
                ("TotalTerminatedProcesses", wintypes.DWORD)]


class _ThreadEntry32(ctypes.Structure):
    _fields_ = [("dwSize", wintypes.DWORD),
                ("cntUsage", wintypes.DWORD),
                ("th32ThreadID", wintypes.DWORD),
                ("th32OwnerProcessID", wintypes.DWORD),
                ("tpBasePri", wintypes.LONG),
                ("tpDeltaPri", wintypes.LONG),
                ("dwFlags", wintypes.DWORD)]


def _prototype(name, result, arguments):
    function = getattr(_kernel32, name)
    function.restype = result
    function.argtypes = arguments
    return function


_create_job = _prototype("CreateJobObjectW", wintypes.HANDLE,
                         [wintypes.LPVOID, wintypes.LPCWSTR])
_set_job_info = _prototype("SetInformationJobObject", wintypes.BOOL,
                           [wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID, wintypes.DWORD])
_assign_job = _prototype("AssignProcessToJobObject", wintypes.BOOL,
                         [wintypes.HANDLE, wintypes.HANDLE])
_query_job = _prototype("QueryInformationJobObject", wintypes.BOOL,
                         [wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID,
                          wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)])
_terminate_job = _prototype("TerminateJobObject", wintypes.BOOL,
                            [wintypes.HANDLE, wintypes.UINT])
_close_handle = _prototype("CloseHandle", wintypes.BOOL, [wintypes.HANDLE])
_snapshot = _prototype("CreateToolhelp32Snapshot", wintypes.HANDLE,
                       [wintypes.DWORD, wintypes.DWORD])
_thread_first = _prototype("Thread32First", wintypes.BOOL,
                           [wintypes.HANDLE, ctypes.POINTER(_ThreadEntry32)])
_thread_next = _prototype("Thread32Next", wintypes.BOOL,
                          [wintypes.HANDLE, ctypes.POINTER(_ThreadEntry32)])
_open_thread = _prototype("OpenThread", wintypes.HANDLE,
                          [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD])
_resume_thread = _prototype("ResumeThread", wintypes.DWORD, [wintypes.HANDLE])
_open_process = _prototype("OpenProcess", wintypes.HANDLE,
                            [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD])
_wait_for_single_object = _prototype("WaitForSingleObject", wintypes.DWORD,
                                     [wintypes.HANDLE, wintypes.DWORD])


def _last_error(operation):
    error = ctypes.get_last_error()
    raise ctypes.WinError(error, operation)


def _job_process_handles(job):
    """Open synchronization handles for all current processes in a job."""
    capacity = 256
    size = 2 * ctypes.sizeof(wintypes.DWORD) + capacity * ctypes.sizeof(ctypes.c_size_t)
    buffer = ctypes.create_string_buffer(size)
    if not _query_job(job, _JOB_OBJECT_BASIC_PROCESS_ID_LIST, buffer, size, None):
        _last_error("QueryInformationJobObject(process list)")
    assigned, count = struct.unpack_from("<II", buffer.raw)
    if count > capacity or count < assigned:
        raise OSError("Windows process job exceeded the process-list capacity")
    handles = []
    for index in range(count):
        pid = struct.unpack_from("<Q", buffer.raw, 8 + index * 8)[0]
        handle = _open_process(_SYNCHRONIZE, False, pid)
        if handle:
            handles.append(handle)
    return handles


def _new_job():
    job = _create_job(None, None)
    if not job:
        _last_error("CreateJobObjectW")
    limits = _ExtendedLimitInformation()
    limits.BasicLimitInformation.LimitFlags = _JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not _set_job_info(job, _JOB_OBJECT_EXTENDED_LIMIT_INFORMATION,
                         ctypes.byref(limits), ctypes.sizeof(limits)):
        error = ctypes.get_last_error()
        _close_handle(job)
        raise ctypes.WinError(error, "SetInformationJobObject")
    return job


def _resume_initial_thread(pid):
    snapshot = _snapshot(_TH32CS_SNAPTHREAD, 0)
    if snapshot == wintypes.HANDLE(-1).value:
        _last_error("CreateToolhelp32Snapshot")
    try:
        entry = _ThreadEntry32()
        entry.dwSize = ctypes.sizeof(entry)
        found = _thread_first(snapshot, ctypes.byref(entry))
        while found:
            if entry.th32OwnerProcessID == pid:
                thread = _open_thread(_THREAD_SUSPEND_RESUME, False, entry.th32ThreadID)
                if not thread:
                    _last_error("OpenThread")
                try:
                    if _resume_thread(thread) == 0xFFFFFFFF:
                        _last_error("ResumeThread")
                    return
                finally:
                    _close_handle(thread)
            entry.dwSize = ctypes.sizeof(entry)
            found = _thread_next(snapshot, ctypes.byref(entry))
    finally:
        _close_handle(snapshot)
    raise OSError("the suspended process has no discoverable primary thread")


def start(command, *, cwd, env, stdout, stderr):
    """Launch a suspended child, attach it to a kill-on-close job, then resume."""
    job = _new_job()
    process = None
    try:
        with suppress_error_dialogs():
            process = subprocess.Popen(
                command, cwd=cwd, env=env, stdout=stdout, stderr=stderr,
                creationflags=_CREATE_NEW_PROCESS_GROUP | _CREATE_SUSPENDED)
            if not _assign_job(job, process._handle):
                _last_error("AssignProcessToJobObject")
            _resume_initial_thread(process.pid)
        process._mangrove_job = job
        return process
    except BaseException:
        try:
            if process is not None:
                process.kill()
                process.wait()
        finally:
            _close_handle(job)
        raise


def _active_processes(job):
    accounting = _BasicAccountingInformation()
    if not _query_job(job, _JOB_OBJECT_BASIC_ACCOUNTING_INFORMATION,
                      ctypes.byref(accounting), ctypes.sizeof(accounting), None):
        _last_error("QueryInformationJobObject")
    return accounting.ActiveProcesses


def terminate(process):
    """Close the process job, killing descendants and reporting live children."""
    job = getattr(process, "_mangrove_job", None)
    if job is None:
        raise RuntimeError("Windows child process has no owned job object")
    handles = []
    try:
        remaining = _active_processes(job) > 0
        if remaining:
            handles = _job_process_handles(job)
            if not _terminate_job(job, 1):
                _last_error("TerminateJobObject")
            for handle in handles:
                status = _wait_for_single_object(handle, 5000)
                if status == _WAIT_TIMEOUT:
                    raise TimeoutError("Windows job process did not terminate within five seconds")
                if status != _WAIT_OBJECT_0:
                    _last_error("WaitForSingleObject(job process)")
            deadline = time.monotonic() + 5
            while _active_processes(job):
                if time.monotonic() >= deadline:
                    raise TimeoutError("Windows job did not become empty within five seconds")
                time.sleep(0.02)
    finally:
        for handle in handles:
            _close_handle(handle)
        _close_handle(job)
        del process._mangrove_job
    if process.poll() is None:
        process.wait(timeout=5)
    return remaining
