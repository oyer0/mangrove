# SPDX-License-Identifier: GPL-3.0-or-later
"""Apply the shared process-local Windows test policy at Python startup."""
import os

if os.name == "nt":
    from pathlib import Path
    from windows_process import install_test_process_policy

    install_test_process_policy(Path(__file__).resolve().parent)
