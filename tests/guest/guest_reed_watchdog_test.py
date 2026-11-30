#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host regression for bounded native Reed guest-controller progress."""

from pathlib import Path
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'tests' / 'guest'))
import guest_safe_test as safe
import guest_mgfs_test as guest


RUN = '0123456789abcdef'

assert guest.native_test_failure('FSTEST1 failed pid=27 status=43\ndeveloper ~:') == \
    'FSTEST1 failed pid=27 status=43'
for text in ('developer ~:', 'FSTEST1 failed pid=27 status=0',
             'quoted FSTEST1 failed pid=27 status=43',
             'FSTEST1 failed pid=0 status=43'):
    assert guest.native_test_failure(text) is None
assert guest.native_test_failure('FSTEST1 failed pid=27 status=43',
                                 expected_status=43) is None
assert guest.native_test_failure('FSTEST1 failed pid=27 status=42',
                                 expected_status=43) == \
    'FSTEST1 failed pid=27 status=42'
assert not guest.expected_failure_returned_to_prompt(
    'FSTEST1 failed pid=27 status=43\nworking...', 43, 43, 'developer ~:')
assert not guest.expected_failure_returned_to_prompt(
    'FSTEST1 failed pid=27 status=43\ndeveloper ~:', 42, 43,
    'developer ~:')
assert guest.expected_failure_returned_to_prompt(
    'FSTEST1 failed pid=27 status=43\ndeveloper ~:', 43, 43,
    'developer ~:')

with tempfile.TemporaryDirectory(prefix='mangrove-reed-watchdog-') as directory:
    control = safe.ReedControl(RUN, 'create')
    control.reed_from_shoot = True
    control.shell_active = True
    control.shell_stage = 23
    control.stage = 9
    control.filename_probe_stage = 6
    control.shell_progress = time.monotonic() - 26
    try:
        control.observe(None, 'Username:', Path(directory), 0)
    except TimeoutError as error:
        assert 'shell stage 23' in str(error)
        assert 'editor stage 9' in str(error)
        assert 'filename probe stage 6' in str(error)
    else:
        raise AssertionError('stalled post-Reed workflow was accepted')

    control.shell_stage = 28
    control.shell_prompt = 'developer /vol/QUAL_MGFS/work:'
    control.shell_progress = time.monotonic()
    try:
        control.observe(None, 'seed.txt\n' + control.shell_prompt, Path(directory), 0)
    except ValueError as error:
        assert 'FSTEST_REED_NO_CONFLICT=1' in str(error)
    else:
        raise AssertionError('completed listing without the fixture filename was accepted')

    control.record = lambda *_: None
    control.observe(None, "'hello world!'  seed.txt\n" + control.shell_prompt,
                    Path(directory), 0)
    assert control.shell_stage == 18

print('Reed guest controller: stalled workflow and missing filename fixture diagnosed')
