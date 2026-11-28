#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compatibility import for guest tests using shared host resource counters."""

import sys
from pathlib import Path

_shared = str(Path(__file__).resolve().parents[1] / "shared")
if _shared not in sys.path:
    sys.path.insert(0, _shared)

from host_resources import (RUSAGE_CHILDREN, RUSAGE_SELF,
                            account_completed_child, getrusage)

__all__ = ["RUSAGE_SELF", "RUSAGE_CHILDREN", "getrusage",
           "account_completed_child"]
