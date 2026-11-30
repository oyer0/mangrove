/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <types.h>
#include <terminal.h>

struct kernel_thread;

void console_init(void);
void console_input(char c);
/* Keyboard characters are routed to the raw key queue while an owned
 * alternate-screen input mode is active. */
void console_input_key(u32 key);
/* Publish only in event mode. Return whether a raw owner was active. */
bool console_publish_key(u32 source, u32 keycode, u32 modifiers,
                         u32 codepoint, u32 flags);
/* A zero key discards all pending repeats from the specified source. */
void console_discard_key_repeats(u32 source, u32 keycode);
void console_reset_key_source(u32 source);
bool console_raw_input_active(void);
/* Drop cooked type-ahead at the authorized terminal session reset. */
void console_discard_cooked_input(void);
/* Ctrl+C goes to the normal-screen event owner or interrupts the foreground
 * child when no normal-screen event owner is active. */
bool console_control_c(u32 source, u32 modifiers);
bool console_set_raw_input(bool enabled, struct kernel_thread *owner);
/* Normal-screen line editors receive cooked type-ahead before raw events. */
bool console_set_raw_input_with_cooked_bytes(bool enabled,
                                             struct kernel_thread *owner);
/* On normal-screen release, preserve queued unmodified text as cooked bytes. */
bool console_set_raw_input_preserving_text(bool enabled,
                                           struct kernel_thread *owner);
/* Reads one key using scheduler-backed indefinite, polling, or timed wait. */
i64 console_read_key_event(u32 timeout_ms, terminal_key_event_t *event);
u64 console_read_bytes(void *buffer, u64 length);
/* Native object reads need errors distinct from an empty input queue. Returns
 * a positive confirmed byte count or a negative MG_ERR_* status. */
i64 console_read_bytes_checked(void *buffer, u64 length);
void console_cancel_waiter(struct kernel_thread *thread);
