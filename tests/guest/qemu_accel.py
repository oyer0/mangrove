#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Platform-aware QEMU accelerator defaults and KVM access preflight."""

import argparse
import os
import platform
import subprocess
import sys


def default_accel(platform_name=None, machine=None):
    """Return the preferred accelerator for an x86-64 Mangrove guest."""
    host = sys.platform if platform_name is None else platform_name
    arch = platform.machine() if machine is None else machine
    if host.startswith("linux"):
        return "kvm"
    if host.startswith("win"):
        return "whpx"
    if host == "darwin" and arch.lower() in ("x86_64", "amd64"):
        return "hvf"
    return "tcg"


def probe_accelerator(accel, qemu="qemu-system-x86_64", popen=subprocess.Popen,
                      timeout=2.0):
    """Check that QEMU initializes an accelerator without attaching a disk."""
    args = [qemu, "-machine", "q35,accel=" + accel, "-cpu",
            "max" if accel == "tcg" else "host", "-smp", "2", "-m", "64M",
            "-nodefaults", "-display", "none", "-serial", "none", "-monitor",
            "none", "-S", "-no-reboot"]
    process = None
    try:
        process = popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        try:
            _, stderr = process.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            process.terminate()
            try:
                _, stderr = process.communicate(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                _, stderr = process.communicate()
            # QEMU was still running after accelerator initialization. The
            # timeout is the expected result for this paused, diskless VM.
            return None
        detail = stderr.decode(errors="replace") if isinstance(stderr, bytes) else (stderr or "")
        return f"QEMU exited during {accel} initialization ({process.returncode}): {detail.strip()}"
    except (OSError, subprocess.TimeoutExpired) as error:
        if process is not None and process.poll() is None:
            process.kill()
            process.wait()
        return f"QEMU {accel} initialization probe failed: {error}"


def resolve_default_accel(qemu="qemu-system-x86_64", platform_name=None,
                          machine=None):
    """Resolve the host default, preserving Linux's mandatory KVM policy."""
    preferred = default_accel(platform_name, machine)
    if preferred == "kvm":
        return preferred, ""
    error = accel_error(preferred, platform_name, qemu=qemu, machine=machine)
    if error:
        return "tcg", error
    return preferred, ""


def select_default_accel(qemu="qemu-system-x86_64"):
    selected, fallback = resolve_default_accel(qemu=qemu)
    if selected == "kvm":
        error = accel_error("kvm", qemu=qemu)
        if error:
            print(error, file=sys.stderr)
            raise SystemExit(2)
    if fallback:
        print(f"QEMU acceleration fallback to {selected}: {fallback}", file=sys.stderr)
    return selected


def accel_error(accel, platform_name=None, device="/dev/kvm",
                open_device=os.open, close_device=os.close,
                qemu="qemu-system-x86_64", qemu_runner=subprocess.run,
                machine=None, probe=None):
    """Return an actionable error if the requested accelerator is unavailable."""
    host = sys.platform if platform_name is None else platform_name
    def runtime_probe(selected):
        if probe is not None:
            return probe(selected, qemu=qemu)
        if qemu_runner is subprocess.run:
            return probe_accelerator(selected, qemu=qemu)
        return None
    if accel == "tcg":
        return None
    if accel == "whpx":
        if not host.startswith("win"):
            return ("WHPX acceleration is available only on Windows. No TCG "
                    "fallback was attempted; select TCG explicitly with "
                    "--accel tcg or the target's *_ACCEL=tcg Make variable.")
        try:
            result = qemu_runner([qemu, "-accel", "help"], capture_output=True,
                                 text=True, timeout=10, check=False)
        except (OSError, subprocess.TimeoutExpired) as error:
            return (f"WHPX was requested, but accelerator discovery failed for "
                    f"{qemu}: {error}. No TCG fallback was attempted; select "
                    "TCG explicitly with --accel tcg.")
        accelerators = (result.stdout + "\n" + result.stderr).split()
        if result.returncode != 0 or "whpx" not in accelerators:
            return (f"WHPX was requested, but QEMU executable {qemu!r} does "
                    "not advertise WHPX acceleration. No TCG fallback was "
                    "attempted; select TCG explicitly with --accel tcg.")
        error = runtime_probe("whpx")
        if error:
            return (f"WHPX was requested, but QEMU could not initialize it: {error}. "
                    "No TCG fallback was attempted; select TCG explicitly with --accel tcg. "
                    "Windows requires the Windows Hypervisor Platform feature and firmware virtualization.")
        return None
    if accel == "hvf":
        if host != "darwin":
            return ("HVF acceleration is available only on macOS. No TCG fallback "
                    "was attempted; select TCG explicitly with --accel tcg.")
        arch = platform.machine() if machine is None else machine
        if arch.lower() not in ("x86_64", "amd64"):
            return ("HVF cannot accelerate Mangrove's x86-64 guest on this host architecture. "
                    "No TCG fallback was attempted; select TCG explicitly with --accel tcg.")
        try:
            result = qemu_runner([qemu, "-accel", "help"], capture_output=True,
                                 text=True, timeout=10, check=False)
        except (OSError, subprocess.TimeoutExpired) as error:
            return f"HVF was requested, but QEMU accelerator discovery failed: {error}. No TCG fallback was attempted."
        accelerators = (result.stdout + "\n" + result.stderr).split()
        if result.returncode != 0 or "hvf" not in accelerators:
            return f"HVF was requested, but QEMU executable {qemu!r} does not advertise HVF. No TCG fallback was attempted."
        error = runtime_probe("hvf")
        if error:
            return f"HVF was requested, but QEMU could not initialize it: {error}. No TCG fallback was attempted."
        return None
    if accel != "kvm":
        raise ValueError("unsupported QEMU accelerator: " + str(accel))
    if not host.startswith("linux"):
        return ("KVM acceleration is available only on Linux. No accelerator "
                "fallback was attempted; select TCG explicitly with "
                "--accel tcg or the target's *_ACCEL=tcg Make variable.")

    try:
        qemu_result = qemu_runner(
            [qemu, "-accel", "help"], capture_output=True, text=True,
            timeout=10, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        return (f"KVM was requested, but QEMU accelerator discovery failed for "
                f"{qemu}: {error}. No TCG fallback was attempted. Install or "
                "select a QEMU binary with KVM support, or explicitly select "
                "TCG with --accel tcg or the target's *_ACCEL=tcg Make variable.")
    accelerators = (qemu_result.stdout + "\n" + qemu_result.stderr).split()
    if qemu_result.returncode != 0 or "kvm" not in accelerators:
        return (f"KVM was requested, but QEMU executable {qemu!r} does not "
                "advertise KVM acceleration (`qemu -accel help`). No TCG "
                "fallback was attempted. Install or select a QEMU binary with "
                "KVM support, or explicitly select TCG with --accel tcg or "
                "the target's *_ACCEL=tcg Make variable.")

    try:
        descriptor = open_device(device, os.O_RDWR | getattr(os, "O_CLOEXEC", 0))
    except OSError as error:
        detail = error.strerror or str(error)
        return (f"KVM was selected, but {device} cannot be opened read/write: "
                f"{detail}. No TCG fallback was attempted. On Linux, check "
                    "that KVM is enabled and that this process has KVM device "
                    "permissions. To opt into emulation explicitly, pass "
                "--accel tcg or set the target's *_ACCEL=tcg Make variable "
                "(for MTS, MTS_ACCEL=tcg).")
    try:
        close_device(descriptor)
    except OSError as error:
        return f"KVM device preflight could not close {device}: {error}"
    error = runtime_probe("kvm")
    if error:
        return f"KVM was requested, but QEMU could not initialize it: {error}. No TCG fallback was attempted."
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--accel", choices=("kvm", "tcg", "whpx", "hvf"))
    parser.add_argument("--default", action="store_true",
                        help="print the available host-preferred backend")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    if args.default:
        preferred = default_accel()
        selected = preferred if preferred == "kvm" else select_default_accel(args.qemu)
        print(f"QEMU acceleration: {selected}")
        return 0
    if args.accel is None:
        parser.error("--accel is required unless --default is used")
    error = accel_error(args.accel, qemu=args.qemu)
    if error:
        parser.error(error)
    print(f"QEMU acceleration selected: {args.accel}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
