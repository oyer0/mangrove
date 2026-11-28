/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Fail closed for Reed services outside the in-memory safe-save fixture. */
#include <stdio.h>
#include <stdlib.h>
#include <mg/clipboard.h>
#include <mg/terminal.h>
#include "../../userspace/reed/config.h"

static void unexpected_safe_save_api(const char *name)
{
    fprintf(stderr, "unexpected host service in Reed safe-save fixture: %s\n",
            name);
    abort();
}

void reed_config_defaults(reed_config_t *config)
{
    (void)config;
    unexpected_safe_save_api("reed_config_defaults");
}

mg_result_t reed_config_load(reed_config_t *config, char *diagnostic,
                             usize diagnostic_capacity)
{
    (void)config; (void)diagnostic; (void)diagnostic_capacity;
    unexpected_safe_save_api("reed_config_load");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_publish_begin(const char *format, u64 size,
                                    mg_clipboard_transfer_t *transfer)
{
    (void)format; (void)size; (void)transfer;
    unexpected_safe_save_api("clipboard_publish_begin");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_write(mg_clipboard_transfer_t *transfer,
                            const void *bytes, usize size)
{
    (void)transfer; (void)bytes; (void)size;
    unexpected_safe_save_api("clipboard_write");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_publish_commit(mg_clipboard_transfer_t *transfer)
{
    (void)transfer;
    unexpected_safe_save_api("clipboard_publish_commit");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_transfer_close(mg_clipboard_transfer_t *transfer)
{
    (void)transfer;
    unexpected_safe_save_api("clipboard_transfer_close");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_get_text(usize limit, char **text, usize *size)
{
    (void)limit; (void)text; (void)size;
    unexpected_safe_save_api("clipboard_get_text");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_alternate_enter(void)
{
    unexpected_safe_save_api("terminal_alternate_enter");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_alternate_leave(void)
{
    unexpected_safe_save_api("terminal_alternate_leave");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_input_raw(bool enabled)
{
    (void)enabled;
    unexpected_safe_save_api("terminal_input_raw");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_cursor_set_visible(bool visible)
{
    (void)visible;
    unexpected_safe_save_api("terminal_cursor_set_visible");
    return MG_ERR_UNSUPPORTED;
}
