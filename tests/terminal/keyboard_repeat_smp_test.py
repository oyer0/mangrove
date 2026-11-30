#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run production USB HID state transitions against a concurrent PIT updater."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
keyboard_path = (ROOT / 'kernel/src/drivers/input/keyboard.c').as_posix()
source = r'''
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <host_mutex.h>
#include <host_thread.h>
#include <types.h>
#include <drivers/input/keyboard.h>
#include <console.h>
#include <timer.h>

typedef host_mutex_t spinlock_t;
void spinlock_init(spinlock_t *lock) { assert(!host_mutex_init(lock)); }
u64 spin_lock_irqsave(spinlock_t *lock) { assert(!host_mutex_lock(lock)); return 0; }
void spin_unlock_irqrestore(spinlock_t *lock, u64 flags) {
    (void)flags; assert(!host_mutex_unlock(lock));
}

static _Atomic u64 fake_time;
static host_mutex_t output_lock = HOST_MUTEX_INITIALIZER;
static char output[100000];
static _Atomic u64 output_count;
static _Atomic bool raw_mode;
static terminal_key_event_t raw_events[32];
static _Atomic u64 raw_event_count;
static _Atomic u64 control_c_calls;
u8 inb(u16 port) { (void)port; return 0; }
void outb(u16 port, u8 value) { (void)port; (void)value; }
u64 timer_uptime_ms(void) { return atomic_load_explicit(&fake_time, memory_order_relaxed); }
bool console_raw_input_active(void) { return atomic_load(&raw_mode); }
bool console_control_c(u32 source, u32 modifiers) { (void)source; (void)modifiers; atomic_fetch_add(&control_c_calls, 1); return true; }
void console_input(char c) {
    assert(!host_mutex_lock(&output_lock));
    u64 index = atomic_load_explicit(&output_count, memory_order_relaxed);
    if (index < sizeof(output)) output[index] = c;
    atomic_store_explicit(&output_count, index + 1U, memory_order_relaxed);
    assert(!host_mutex_unlock(&output_lock));
}
bool console_publish_key(u32 source,u32 k,u32 m,u32 c,u32 f) {
    if (!atomic_load(&raw_mode)) return false;
    u64 index = atomic_fetch_add(&raw_event_count, 1);
    if (index < sizeof(raw_events) / sizeof(raw_events[0]))
        raw_events[index] = (terminal_key_event_t){
            .version=2,.keycode=k,.modifiers=m,.codepoint=c,.flags=f,.source=source};
    return true;
}
void console_discard_key_repeats(u32 source, u32 key) {(void)source; (void)key;}
void console_reset_key_source(u32 source) {(void)source;}

'''
post = r'''
static void *report_worker(void *unused) {
    (void)unused;
    const u8 pressed[1] = {0x04};
    for (unsigned i = 0; i < 5000; i++) {
        usb_keyboard_handler(7, 77, 0, pressed, 1);
        usb_keyboard_handler(7, 77, 0, pressed, 0);
    }
    return NULL;
}
static void *repeat_worker(void *unused) {
    (void)unused;
    for (unsigned i = 0; i < 5000; i++) {
        atomic_fetch_add_explicit(&fake_time, 40, memory_order_relaxed);
        keyboard_update();
    }
    return NULL;
}
int main(void) {
    const u8 key_a[1] = {0x04};
    usb_keyboard_sources_init();

    /* Exact press/hold/release contract: one initial character, repeats only
     * after the delay, and no events after release. */
    usb_keyboard_handler(1, 11, 0, key_a, 1);
    assert(atomic_load(&output_count) == 1 && output[0] == 'a');
    atomic_store(&fake_time, 399); keyboard_update();
    assert(atomic_load(&output_count) == 1);
    atomic_store(&fake_time, 400); keyboard_update();
    assert(atomic_load(&output_count) == 2 && output[1] == 'a');
    usb_keyboard_handler(1, 11, 0, key_a, 0);
    atomic_store(&fake_time, 10000); keyboard_update();
    assert(atomic_load(&output_count) == 2);

    /* Control/application modifiers do not fall through as printable bytes
     * to cooked console readers. The event-mode path preserves key identity
     * and the complete modifier mask for the application to interpret. */
    const u8 key_c[1] = {0x06};
    usb_keyboard_handler(1, 11, 0x01, key_c, 1);
    const u8 no_keys[1] = {0};
    usb_keyboard_handler(1, 11, 0, no_keys, 0);
    const u8 key_q[1] = {0x14};
    usb_keyboard_handler(1, 11, 0x04, key_q, 1);
    usb_keyboard_handler(1, 11, 0, no_keys, 0);
    assert(atomic_load(&output_count) == 2);
    assert(atomic_load(&control_c_calls) == 1U);

    atomic_store(&raw_mode, true);
    atomic_store(&raw_event_count, 0);
    usb_keyboard_handler(2, 22, 0x01, key_c, 1);
    const u8 key_left[1] = {0x50};
    usb_keyboard_handler(2, 22, 0x04, key_left, 1);
    usb_keyboard_handler(2, 22, 0, no_keys, 0);
    assert(atomic_load(&control_c_calls) == 2U);
    assert(atomic_load(&raw_event_count) == 7U);
    assert(raw_events[4].keycode == 0x50 && raw_events[4].modifiers == 0x04 &&
           raw_events[4].codepoint == 0);
    assert(raw_events[5].keycode == 0x50 && raw_events[5].flags == TERMINAL_KEY_EVENT_RELEASE);
    atomic_store(&raw_mode, false);

    /* Rapid deliberate taps of the same key remain two distinct ordinary
     * characters; stopping typematic must not erase either make event. */
    usb_keyboard_handler(1, 11, 0, key_a, 1);
    usb_keyboard_handler(1, 11, 0, no_keys, 0);
    usb_keyboard_handler(1, 11, 0, key_a, 1);
    usb_keyboard_handler(1, 11, 0, no_keys, 0);
    assert(atomic_load(&output_count) == 4);
    assert(output[2] == 'a' && output[3] == 'a');
    atomic_store(&fake_time, 20000); keyboard_update();
    assert(atomic_load(&output_count) == 4);

    /* Timer processing and xHCI reports overlap on the same source. The
     * source lock must keep report identity and repeat deadline coherent. */
    host_thread_t reports, repeats;
    assert(!host_thread_create(&reports, report_worker, NULL));
    assert(!host_thread_create(&repeats, repeat_worker, NULL));
    assert(!host_thread_join(&reports));
    assert(!host_thread_join(&repeats));
    u64 before_remove = atomic_load(&output_count);
    usb_keyboard_remove(7, 77);
    atomic_store(&fake_time, UINT64_MAX / 2U);
    keyboard_update();
    assert(atomic_load(&output_count) == before_remove);

    /* A stale disconnect generation must not clear a later device instance. */
    usb_keyboard_handler(9, 90, 0, key_a, 1);
    usb_keyboard_remove(9, 89);
    atomic_store(&fake_time, UINT64_MAX / 2U + 1000U);
    keyboard_update();
    assert(atomic_load(&output_count) > before_remove);

    /* A failed controller closes every USB source, including the source of
     * an in-flight report that has not reached the keyboard state machine. */
    atomic_store(&raw_mode, true);
    atomic_store(&raw_event_count, 0);
    usb_keyboard_handler(10, 100, 0, key_a, 1);
    usb_keyboard_retire_controller();
    assert(atomic_load(&raw_event_count) == 3);
    assert(raw_events[1].source == 9 && raw_events[1].flags == TERMINAL_KEY_EVENT_RELEASE);
    assert(raw_events[2].source == 10 && raw_events[2].flags == TERMINAL_KEY_EVENT_RELEASE);
    usb_keyboard_handler(10, 100, 0, key_a, 1);
    usb_keyboard_handler(11, 110, 0, key_a, 1);
    atomic_fetch_add(&fake_time, 1000);
    keyboard_update();
    assert(atomic_load(&raw_event_count) == 3);
    puts("keyboard input: repeat delay/release, concurrent HID/PIT updates, and source retirement passed");
}
'''

with tempfile.TemporaryDirectory(prefix='mangrove-keyboard-smp-') as directory:
    temp = Path(directory)
    stub = temp / 'spinlock.h'
    stub.write_text('#pragma once\n#include <host_mutex.h>\n#include <types.h>\n'
                    'typedef host_mutex_t spinlock_t;\n'
                    'void spinlock_init(spinlock_t *);\n'
                    'u64 spin_lock_irqsave(spinlock_t *);\n'
                    'void spin_unlock_irqrestore(spinlock_t *,u64);\n')
    cfile = temp / 'test.c'
    cfile.write_text(source + f'\n#include "{keyboard_path}"\n' + post)
    binary = temp / 'test'
    command = [sys.argv[1] if len(sys.argv) > 1 else 'cc', '-std=gnu17',
               '-Wall', '-Wextra', '-Werror',
               '-fsanitize=address,undefined', '-ffunction-sections',
               '-fdata-sections', '-I', str(temp), '-I', str(ROOT / 'tests/shared'),
               '-I', str(ROOT / 'kernel/include'),
               '-I', str(ROOT / 'include'), '-idirafter', str(ROOT / 'libc/include'),
               '-Wl,--gc-sections',
               str(cfile), '-o', str(binary)]
    if sys.platform != 'win32':
        command.insert(4, '-pthread')
    subprocess.run(command, check=True)
    subprocess.run([str(binary)], check=True, timeout=30,
                   env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
