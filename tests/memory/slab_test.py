#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run sanitizer-backed host regressions against production slab.c."""
from pathlib import Path
import os
import argparse
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/shared"))
from windows_process import run_without_error_dialogs

TEMP_ROOT = ROOT / "build/slab-host-test-tmp"
TEMP_ROOT.mkdir(parents=True, exist_ok=True)
arguments = list(sys.argv[1:])
CC = arguments.pop(0) if arguments and not arguments[0].startswith("--") \
    else "cc"
parser = argparse.ArgumentParser(description=__doc__)
test_mode = parser.add_mutually_exclusive_group()
test_mode.add_argument("--empty-reserve", action="store_true")
test_mode.add_argument("--reclaim-race", action="store_true",
                       help="run only the concurrent backing retirement regression")
parser.add_argument("--cache-capacity", type=int, default=2)
parser.add_argument("--refill-batch", type=int, default=2)
args = parser.parse_args(arguments)
EMPTY_RESERVE = args.empty_reserve
BUILD_TIMEOUT_SECONDS = 120
TEST_TIMEOUT_SECONDS = 300
THREAD_FLAGS = [] if os.name == "nt" else ["-pthread"]
if not 1 <= args.cache_capacity <= 16 or not 1 <= args.refill_batch <= 16:
    parser.error("cache capacity and refill batch must be between 1 and 16")

with tempfile.TemporaryDirectory(prefix="mangrove-slab-",
                                 dir=TEMP_ROOT) as directory:
    environment = dict(os.environ)
    environment["ASAN_OPTIONS"] = "detect_leaks=0"
    modes = (1,) if EMPTY_RESERVE else (0, 1)
    for deep_validation in modes:
        binary = Path(directory) / f"slab-test-deep-{deep_validation}"
        command = [
            CC,
            "-std=gnu11",
            "-O1",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            *THREAD_FLAGS,
            "-fsanitize=address,undefined",
            "-DSLAB_CORE_DIAGNOSTICS=1",
            f"-DSLAB_DEEP_VALIDATION={deep_validation}",
            f"-DSLAB_LOCAL_CACHE_CAPACITY={args.cache_capacity}",
            f"-DSLAB_LOCAL_REFILL_BATCH={args.refill_batch}",
            "-Ikernel/include",
            "-Iinclude",
            "-idirafter",
            "libc/include",
        ]
        if EMPTY_RESERVE:
            command.append("-DSLAB_EMPTY_RESERVE_PER_CLASS=1")
        command.extend(["tests/memory/slab_test.c", "-o", str(binary)])
        subprocess.run(command, cwd=ROOT, check=True,
                       timeout=BUILD_TIMEOUT_SECONDS)

        def run_test(arguments):
            result = run_without_error_dialogs(
                [str(binary), *arguments], cwd=ROOT, env=environment,
                timeout=TEST_TIMEOUT_SECONDS, capture_output=True, text=True)
            if result.stdout:
                print(result.stdout, end="")
            if result.stderr:
                print(result.stderr, end="", file=sys.stderr)
            result.check_returncode()

        if EMPTY_RESERVE:
            run_test(["--empty-reserve"])
        else:
            run_test(["--reclaim-race"])
            if not args.reclaim_race:
                run_test([])
                run_test(["--classifier-boundaries"])
                run_test(["--classifier-concurrency"])
                run_test(["--cpu-cache"])
        test_name = "slab reclaim race" if args.reclaim_race else "slab host tests"
        print(f"{test_name} passed with deep validation={deep_validation}, "
              f"cache capacity={args.cache_capacity}, "
              f"refill batch={args.refill_batch}")
