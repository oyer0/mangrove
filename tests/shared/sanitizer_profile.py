#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Describe the sanitizer instrumentation selected for a host test run."""

import os


def sanitizer_name():
    configured = os.environ.get("MANGROVE_SANITIZER_NAME")
    if configured:
        return configured
    if (os.name == "nt" and
            os.environ.get("MANGROVE_WINDOWS_TEST_PROFILE") == "heap"):
        return "undefined"
    return "address,undefined"


def sanitizer_label():
    name = sanitizer_name()
    if name == "address,undefined":
        return "ASan/UBSan"
    if name == "undefined":
        return "UBSan"
    return name
