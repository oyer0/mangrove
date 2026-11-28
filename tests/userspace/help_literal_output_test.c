/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <mg/object.h>
#include <mg/types.h>

#include "../../userspace/common/help.h"

static u8 output[512];
static usize output_length;

mg_result_t console_write_literal(const void *buffer, usize length)
{
    if (length > sizeof(output) - output_length)
        return MG_ERR_BUFFER_TOO_SMALL;
    memcpy(output + output_length, buffer, length);
    output_length += length;
    return (mg_result_t)length;
}

#include "../../userspace/common/help.c"

#ifdef _WIN32
mg_result_t file_open(const char *path, u32 flags)
{ (void)path; (void)flags; ExitProcess(125U); return MG_ERR_IO; }
mg_result_t handle_close(mg_handle_t handle)
{ (void)handle; ExitProcess(125U); return MG_ERR_IO; }
mg_result_t object_read(mg_handle_t handle, void *buffer, usize length)
{ (void)handle; (void)buffer; (void)length; ExitProcess(125U); return MG_ERR_IO; }
mg_result_t path_info(const char *path, mg_path_info_t *out_info)
{ (void)path; (void)out_info; ExitProcess(125U); return MG_ERR_IO; }
mg_result_t directory_open(const char *path)
{ (void)path; ExitProcess(125U); return MG_ERR_IO; }
mg_result_t directory_read_batch(mg_handle_t handle,
                                 mg_directory_entry_t *out_entries,
                                 usize capacity, usize *out_count)
{ (void)handle; (void)out_entries; (void)capacity; (void)out_count; ExitProcess(125U); return MG_ERR_IO; }
mg_result_t terminal_get_size(mg_terminal_size_t *out_size)
{ (void)out_size; ExitProcess(125U); return MG_ERR_IO; }
#endif

int main(void)
{
    static const char option[] = "\x1b{cls}";
    static const char name[] = "\x1b{at:1,1}";
    static const char expected[] =
        "Unknown option: \x1b{cls}\n"
        "Usage: view FILE\n"
        "Try '\x1b{at:1,1} --help' for more information.\n";

    command_usage_error(name, "view FILE", option);
    assert(output_length == sizeof(expected) - 1U);
    assert(memcmp(output, expected, sizeof(expected) - 1U) == 0);
    return 0;
}
