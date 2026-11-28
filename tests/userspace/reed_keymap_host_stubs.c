/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Fail closed for editor services outside the production keymap fixture. */
#define REED_KEYMAP_FIXTURE_STUB_HANDLE_CLOSE
#include "reed_large_document_host_stubs.c"
#include <mg/clipboard.h>
#include "../../userspace/common/help.h"

int command_print_help(const char *argv0)
{
    (void)argv0;
    unexpected_host_api("command_print_help");
    return -1;
}

void command_usage_error(const char *argv0, const char *usage,
                         const char *option)
{
    (void)argv0; (void)usage; (void)option;
    unexpected_host_api("command_usage_error");
}

mg_result_t clipboard_query_format(u32 index, mg_clipboard_info_t *info)
{
    (void)index; (void)info;
    unexpected_host_api("clipboard_query_format");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_query(mg_clipboard_info_t *info)
{
    (void)info;
    unexpected_host_api("clipboard_query");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_clear(void)
{
    unexpected_host_api("clipboard_clear");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_publish_begin(const char *format, u64 size,
                                    mg_clipboard_transfer_t *transfer)
{
    (void)format; (void)size; (void)transfer;
    unexpected_host_api("clipboard_publish_begin");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_write(mg_clipboard_transfer_t *transfer,
                            const void *bytes, usize size)
{
    (void)transfer; (void)bytes; (void)size;
    unexpected_host_api("clipboard_write");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_publish_commit(mg_clipboard_transfer_t *transfer)
{
    (void)transfer;
    unexpected_host_api("clipboard_publish_commit");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_read_begin(const char *format,
                                 mg_clipboard_transfer_t *transfer)
{
    (void)format; (void)transfer;
    unexpected_host_api("clipboard_read_begin");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_read(mg_clipboard_transfer_t *transfer, void *bytes,
                           usize capacity, usize *out_read)
{
    (void)transfer; (void)bytes; (void)capacity; (void)out_read;
    unexpected_host_api("clipboard_read");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_transfer_close(mg_clipboard_transfer_t *transfer)
{
    (void)transfer;
    unexpected_host_api("clipboard_transfer_close");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_set_text(const char *text, usize size)
{
    (void)text; (void)size;
    unexpected_host_api("clipboard_set_text");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t clipboard_get_text(usize limit, char **text, usize *size)
{
    (void)limit; (void)text; (void)size;
    unexpected_host_api("clipboard_get_text");
    return MG_ERR_UNSUPPORTED;
}
