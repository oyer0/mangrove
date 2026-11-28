#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the QEMU trace events and file backend used by lifetime qualification."""

import argparse
from datetime import datetime, timezone
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
EVENTS = (
    "bdrv_co_pwritev_part",
    "scsi_disk_new_request",
    "scsi_disk_dma_command_WRITE",
    "usb_msd_cmd_complete",
    "usb_msd_cmd_cancel",
    "usb_port_detach",
)
LOG_PROBE_EVENTS = ("qmp_enter_query_version", "qmp_exit_query_version")
LOG_LIMIT = 64 * 1024


def retain_failure(workspace, qemu, detail, status=1):
    result = "INTERRUPTED" if status == 130 else "FAIL"
    summary = workspace / "summary.txt"
    try:
        summary.write_text(
            f"QEMU: {qemu}\nResult: {result}\nReason: {detail}\n",
            encoding="utf-8",
        )
    except OSError as error:
        print(f"Could not write the QEMU trace failure summary: {error}",
              file=sys.stderr)

    evidence = ROOT / "build" / "qemu-trace-failures"
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    target = evidence / f"{stamp}-{os.getpid()}"
    # TMPDIR may be on another filesystem, so rename is not reliable here.
    try:
        evidence.mkdir(parents=True, exist_ok=True)
        shutil.copytree(workspace, target)
    except OSError as error:
        print(f"QEMU trace preflight {result.lower()}: {detail}", file=sys.stderr)
        print(f"Could not copy diagnostics into build/: {error}", file=sys.stderr)
        print(f"Owned diagnostic workspace retained at: {workspace}", file=sys.stderr)
        return status
    try:
        shutil.rmtree(workspace)
    except OSError as error:
        print(f"Could not remove temporary diagnostic workspace {workspace}: {error}",
              file=sys.stderr)
    print(f"QEMU trace preflight {result.lower()}: {detail}", file=sys.stderr)
    print(f"Bounded diagnostic evidence: {target}", file=sys.stderr)
    return status


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()

    qemu = shutil.which(args.qemu) or args.qemu
    try:
        event_check = subprocess.run(
            [qemu, "-trace", "help"], capture_output=True, text=True,
            check=False, timeout=30,
        )
    except (OSError, subprocess.SubprocessError) as error:
        print(f"Could not inspect QEMU trace capabilities for {qemu}: {error}",
              file=sys.stderr)
        return 1
    inventory = event_check.stdout + "\n" + event_check.stderr
    names = {line.split()[0] for line in inventory.splitlines() if line.split()}
    missing = [name for name in (*EVENTS, *LOG_PROBE_EVENTS) if name not in names]
    if event_check.returncode or missing:
        print(f"QEMU trace inventory check failed for {qemu}.", file=sys.stderr)
        if missing:
            print("Missing events: " + ", ".join(missing), file=sys.stderr)
        if inventory.strip():
            print(inventory[-LOG_LIMIT:], file=sys.stderr)
        return 1

    try:
        net_check = subprocess.run(
            [qemu, "-netdev", "help"], capture_output=True, text=True,
            check=False, timeout=30,
        )
    except (OSError, subprocess.SubprocessError) as error:
        print(f"Could not inspect QEMU network backends for {qemu}: {error}",
              file=sys.stderr)
        return 1
    net_inventory = net_check.stdout + "\n" + net_check.stderr
    if net_check.returncode or not any(
            line.strip() == "user" for line in net_inventory.splitlines()):
        print(f"QEMU user-mode networking (SLIRP) is unavailable in {qemu}.",
              file=sys.stderr)
        if net_inventory.strip():
            print(net_inventory[-LOG_LIMIT:], file=sys.stderr)
        return 1

    temp_root = Path(os.environ.get("TMPDIR") or ROOT / "build" / "test-tmp")
    try:
        temp_root.mkdir(parents=True, exist_ok=True)
        workspace = Path(tempfile.mkdtemp(prefix="mangrove-qemu-trace-", dir=temp_root))
    except OSError as error:
        print(f"Could not create the QEMU trace preflight workspace: {error}",
              file=sys.stderr)
        return 1
    event_file = workspace / "events"
    trace_file = workspace / "trace.bin"
    trace_text = workspace / "trace.log"
    qemu_log = workspace / "qemu.log"
    detail = "QEMU did not create a Simple trace file"
    try:
        event_file.write_text(
            "\n".join((*EVENTS, *LOG_PROBE_EVENTS)) + "\n", encoding="ascii")
    except OSError as error:
        return retain_failure(
            workspace, qemu, f"could not write the trace event inventory: {error}")

    try:
        process = subprocess.run(
            [qemu, "-machine", "none", "-accel", "tcg", "-display", "none",
             "-nodefaults", "-S", "-qmp", "stdio", "-d",
             "trace:qmp_enter_query_version", "-D",
             str(trace_text), "-trace", f"events={event_file},file={trace_file}"],
            input=(b'{"execute":"qmp_capabilities"}\n'
                   b'{"execute":"query-version"}\n'
                   b'{"execute":"quit"}\n'),
            capture_output=True, timeout=10, check=False,
        )
        qemu_log.write_bytes(process.stdout[-LOG_LIMIT:] + process.stderr[-LOG_LIMIT:])
        if process.returncode:
            detail = f"QEMU trace probe exited with status {process.returncode}"
        elif not trace_file.is_file() or trace_file.stat().st_size == 0:
            detail = "QEMU did not create a nonempty Simple trace file"
        elif not trace_text.is_file() or "qmp_enter_query_version" not in trace_text.read_text(
                encoding="utf-8", errors="replace"):
            detail = "QEMU did not write the log-backend trace event"
        else:
            detail = "QEMU Simple file and live text trace probes passed"
    except (OSError, subprocess.SubprocessError) as error:
        detail = f"could not start QEMU: {error}"
    except KeyboardInterrupt:
        return retain_failure(workspace, qemu, "interrupted during QEMU trace probe", 130)

    if detail != "QEMU Simple file and live text trace probes passed":
        if qemu_log.exists():
            with qemu_log.open("r", encoding="utf-8", errors="replace") as log:
                print(log.read(LOG_LIMIT), file=sys.stderr)
        if trace_text.exists():
            with trace_text.open("r", encoding="utf-8", errors="replace") as log:
                print(log.read(LOG_LIMIT), file=sys.stderr)
        return retain_failure(workspace, qemu, detail)

    shutil.rmtree(workspace)
    print(f"QEMU trace preflight PASS: {qemu}")
    print("Events: " + ", ".join(EVENTS))
    print("User-mode networking: available")
    print("Simple binary trace and live text log: verified; storage devices were not opened")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
