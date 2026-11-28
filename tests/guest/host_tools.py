#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host utility discovery shared by disposable guest test runners."""

import shutil


def path(name):
    executable = shutil.which(name)
    if executable is None:
        raise FileNotFoundError("required host utility not found: " + name)
    return executable
