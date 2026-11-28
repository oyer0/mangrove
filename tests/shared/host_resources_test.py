#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Positive CPU accounting controls for the shared host resource adapter."""

import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
SHARED = ROOT / "tests/shared"
if str(SHARED) not in sys.path:
    sys.path.insert(0, str(SHARED))

from host_resources import RUSAGE_CHILDREN, RUSAGE_SELF, getrusage


def _cpu_sum(usage):
    return usage.ru_utime + usage.ru_stime


def _spin_for(seconds):
    end = time.process_time() + seconds
    value = 1
    while time.process_time() < end:
        value = (value * 1664525 + 1013904223) & 0xffffffff
    assert value >= 0


def _child_source(seconds):
    return (
        "import time; end=time.process_time()+" + repr(seconds) +
        "; value=1\n"
        "while time.process_time()<end:\n"
        " value=(value*1664525+1013904223)&0xffffffff\n"
        "print('child-cpu-control',value)\n")


def main():
    if os.name == "nt":
        from windows_process import (enable_process_error_dialog_suppression,
                                     install_test_process_policy)
        enable_process_error_dialog_suppression()
        install_test_process_policy(SHARED)

    self_before = getrusage(RUSAGE_SELF)
    _spin_for(0.10)
    self_after = getrusage(RUSAGE_SELF)
    self_delta = _cpu_sum(self_after) - _cpu_sum(self_before)
    if self_delta < 0.05:
        raise AssertionError(
            f"self CPU usage did not increase for a busy workload: {self_delta}")
    if self_after.ru_maxrss <= 0:
        raise AssertionError("self peak resident memory was not reported")

    children_before = getrusage(RUSAGE_CHILDREN)
    first = subprocess.Popen(
        [sys.executable, "-c", _child_source(0.12)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    first_status = first.wait(timeout=15)
    children_after_first_wait = getrusage(RUSAGE_CHILDREN)
    repeated_status = first.wait(timeout=15)
    first_stdout, first_stderr = first.communicate(timeout=15)
    children_after_repeated_waits = getrusage(RUSAGE_CHILDREN)
    first_delta = (_cpu_sum(children_after_first_wait) -
                   _cpu_sum(children_before))
    if first_status != 0 or repeated_status != first_status:
        raise AssertionError(
            f"first child status changed across wait: {first_status}/{repeated_status}")
    if "child-cpu-control" not in first_stdout or first_stderr:
        raise AssertionError(
            f"first child output/status was not preserved: "
            f"stdout={first_stdout!r}, stderr={first_stderr!r}")
    if first_delta < 0.05:
        raise AssertionError(
            f"completed first child CPU was not accounted: {first_delta}")
    if (_cpu_sum(children_after_repeated_waits) !=
            _cpu_sum(children_after_first_wait)):
        raise AssertionError("repeated wait/communicate double-counted the first child")

    second = subprocess.Popen(
        [sys.executable, "-c", _child_source(0.12)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    second_stdout, second_stderr = second.communicate(timeout=15)
    children_after_communicate = getrusage(RUSAGE_CHILDREN)
    second_status = second.wait(timeout=15)
    children_after_second_wait = getrusage(RUSAGE_CHILDREN)
    second_delta = (_cpu_sum(children_after_communicate) -
                    _cpu_sum(children_after_repeated_waits))
    if second_status != 0 or "child-cpu-control" not in second_stdout or second_stderr:
        raise AssertionError(
            f"second child status/output was not preserved: status={second_status}, "
            f"stdout={second_stdout!r}, stderr={second_stderr!r}")
    if second_delta < 0.05:
        raise AssertionError(
            f"communicate-completed child CPU was not accounted: {second_delta}")
    if (_cpu_sum(children_after_second_wait) !=
            _cpu_sum(children_after_communicate)):
        raise AssertionError("wait after communicate double-counted the second child")

    print("PASS host resource adapter: self CPU growth, waited-child CPU totals, "
          "communicate accounting and exactly-once child aggregation")


if __name__ == "__main__":
    main()
