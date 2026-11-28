#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host-reference checks for the production C time implementation."""
import os
from datetime import date, datetime, timedelta, timezone
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CC = sys.argv[1] if len(sys.argv) > 1 else "gcc"
WEEK_FORMAT_END = 4133980800
SECONDS_PER_DAY = 86400
ALIASES = {
    "clock": "mg_time_clock",
    "difftime": "mg_time_difftime",
    "mktime": "mg_time_mktime",
    "time": "mg_time_time",
    "timespec_get": "mg_time_timespec_get",
    "asctime": "mg_time_asctime",
    "asctime_r": "mg_time_asctime_r",
    "ctime": "mg_time_ctime",
    "ctime_r": "mg_time_ctime_r",
    "gmtime": "mg_time_gmtime",
    "gmtime_r": "mg_time_gmtime_r",
    "localtime": "mg_time_localtime",
    "localtime_r": "mg_time_localtime_r",
    "strftime": "mg_time_strftime",
}


def run(args):
    try:
        result = subprocess.run(args, cwd=ROOT, text=True, capture_output=True,
                                timeout=60, env={**os.environ,
                                    "ASAN_OPTIONS": "detect_leaks=0",
                                    "LC_ALL": "C", "TZ": "UTC"})
    except subprocess.TimeoutExpired as error:
        def partial(value):
            if value is None:
                return ""
            return value.decode(errors="replace") if isinstance(value, bytes) else value
        raise RuntimeError(f"{' '.join(map(str,args))} timed out after "
                           f"{error.timeout}s\n{partial(error.stdout)}"
                           f"{partial(error.stderr)}") from error
    if result.returncode:
        raise RuntimeError(f"{' '.join(map(str,args))}\n"
                           f"{result.stdout}{result.stderr}")
    return result


def week_format_reference():
    """Independent Gregorian oracle for POSIX %G/%g/%V/%U/%W."""
    first = date(1970, 1, 1)
    for seconds in range(0, WEEK_FORMAT_END, SECONDS_PER_DAY):
        current = first + timedelta(days=seconds // SECONDS_PER_DAY)
        iso = current.isocalendar()
        day_of_year = current.timetuple().tm_yday - 1
        sunday_week = (day_of_year + 7 - ((current.weekday() + 1) % 7)) // 7
        monday_week = (day_of_year + 7 - current.weekday()) // 7
        yield (f"{iso.year:04d}|{iso.year % 100:02d}|{iso.week:02d}|"
               f"{sunday_week:02d}|{monday_week:02d}")


def calendar_reference(timestamp):
    value = datetime(1970, 1, 1, tzinfo=timezone.utc) + timedelta(
        seconds=timestamp)
    return (value.second, value.minute, value.hour, value.day,
            value.month - 1, value.year - 1900,
            (value.weekday() + 1) % 7, value.timetuple().tm_yday - 1, 0)


def check_calendar_reference(output):
    rows = [line.split("|") for line in output.splitlines()
            if line.startswith("calendar|")]
    if len(rows) != 7:
        raise RuntimeError(f"calendar dump has {len(rows)} records, expected 7")
    for row in rows:
        if len(row) != 20:
            raise RuntimeError(f"malformed calendar record: {row!r}")
        timestamp = int(row[1])
        expected = calendar_reference(timestamp)
        utc = tuple(map(int, row[2:11]))
        local = tuple(map(int, row[11:20]))
        if utc != expected or local != expected:
            raise RuntimeError(
                f"calendar mismatch at timestamp {timestamp}: "
                f"UTC={utc}, local={local}, expected={expected}")


def main():
    with tempfile.TemporaryDirectory(prefix="mangrove-time-libc-") as temp:
        folder = Path(temp)
        flags = [CC, "-std=gnu17", "-O1", "-g", "-Wall", "-Wextra",
                 "-Werror", "-fno-builtin", "-fsanitize=address,undefined",
                 "-fno-sanitize-recover=all"]
        common = ["-nostdinc", "-I" + str(ROOT / "libc/include"),
                  "-I" + str(ROOT / "include")]
        production = folder / "time-standard.o"
        command = flags + common
        command += ["-D" + source + "=" + alias
                    for source, alias in ALIASES.items()]
        command += ["-D__errno_location=probe_errno_location",
                    "-c", str(ROOT / "libc/src/time_standard.c"),
                    "-o", str(production)]
        run(command)
        conversion = folder / "time-convert.o"
        run(flags + common + ["-c", str(ROOT / "libc/src/time_convert.c"),
                              "-o", str(conversion)])
        output = folder / "time-libc-test"
        run(flags + ["-D_DEFAULT_SOURCE=1",
                     str(ROOT / "tests/userspace/time_libc_test.c"),
                     str(production), str(conversion), "-o", str(output)])
        result = run([output])
        print(result.stdout.strip())
        if os.name == "nt":
            calendar_result = run([output, "--calendar-dump"])
            check_calendar_reference(calendar_result.stdout)
            print("Calendar breakdown: 7 UTC timestamps, including pre-epoch "
                  "values, matched Python's independent Gregorian oracle")
        week_result = run([output, "--week-format-dump"])
        actual_rows = week_result.stdout.splitlines()
        expected_rows = list(week_format_reference())
        if actual_rows != expected_rows:
            mismatch = next((index for index, (actual, expected) in
                             enumerate(zip(actual_rows, expected_rows))
                             if actual != expected),
                            min(len(actual_rows), len(expected_rows)))
            raise RuntimeError(
                f"week-format oracle mismatch at day index {mismatch}: "
                f"Mangrove={actual_rows[mismatch:mismatch+1]!r}, "
                f"reference={expected_rows[mismatch:mismatch+1]!r}; "
                f"rows={len(actual_rows)} expected={len(expected_rows)}")
        print(f"Week formatting: {len(expected_rows)} daily POSIX week-year, "
              "ISO week and week-number values matched Python's Gregorian oracle")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
