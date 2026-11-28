/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Unicode fixture calls only pure editor helpers. OS-facing paths fail
 * loudly if a future test accidentally reaches them. */
#include <mg/object.h>
#include <mg/terminal.h>

mg_result_t object_read(mg_handle_t handle, void *buffer, usize length)
{
    (void)handle; (void)buffer; (void)length; __builtin_trap();
}

mg_result_t object_write_all(mg_handle_t handle, const void *buffer,
                             usize length)
{
    (void)handle; (void)buffer; (void)length; __builtin_trap();
}

mg_result_t console_begin_transaction(void) { __builtin_trap(); }
mg_result_t console_end_transaction(void) { __builtin_trap(); }

mg_result_t console_write_literal(const void *buffer, usize length)
{
    (void)buffer; (void)length; __builtin_trap();
}

mg_result_t terminal_read_key_event(u32 timeout_ms,
                                    mg_terminal_key_event_t *out_event)
{
    (void)timeout_ms; (void)out_event; __builtin_trap();
}

mg_result_t terminal_cursor_set_visible(bool visible)
{
    (void)visible; __builtin_trap();
}

mg_result_t terminal_clear_line(void) { __builtin_trap(); }
mg_result_t terminal_clear_screen(void) { __builtin_trap(); }
mg_result_t terminal_overlay_clear(void) { __builtin_trap(); }
mg_result_t terminal_prepare_input_line(void) { __builtin_trap(); }
mg_result_t terminal_update_begin(void) { __builtin_trap(); }
mg_result_t terminal_update_end(void) { __builtin_trap(); }

mg_result_t terminal_input_cursor(u32 offset, u32 extent)
{
    (void)offset; (void)extent; __builtin_trap();
}

mg_result_t terminal_input_raw(bool enabled)
{
    (void)enabled; __builtin_trap();
}

mg_result_t terminal_write_styled(const void *buffer, usize length,
                                  mg_terminal_color_t foreground,
                                  mg_terminal_color_t background)
{
    (void)buffer; (void)length; (void)foreground; (void)background;
    __builtin_trap();
}
