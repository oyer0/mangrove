/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Reed host fixtures use in-memory editor operations only. */
#include <stdio.h>
#include <stdlib.h>
#include <mg/error.h>
#include <mg/filesystem.h>
#include <mg/object.h>
#include <mg/terminal.h>
#include "../../userspace/common/app_directory.h"
#include "../../userspace/common/path.h"

static void unexpected_host_api(const char *name)
{
    fprintf(stderr, "unexpected filesystem or terminal call in Reed in-memory fixture: %s\n",
            name);
    abort();
}

mg_result_t app_directory_path(mg_app_directory_kind_t kind,
                               const char *application, char *path,
                               usize capacity)
{
    (void)kind; (void)application; (void)path; (void)capacity;
    unexpected_host_api("app_directory_path");
    return MG_ERR_UNSUPPORTED;
}

bool result_is_error(mg_result_t result)
{
    (void)result;
    unexpected_host_api("result_is_error");
    return true;
}

const char *error_string(mg_result_t error)
{
    (void)error;
    unexpected_host_api("error_string");
    return "unexpected host API call";
}

mg_result_t path_info(const char *path, mg_path_info_t *out_info)
{
    (void)path; (void)out_info;
    unexpected_host_api("path_info");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_open(const char *path, u32 flags)
{
    (void)path; (void)flags;
    unexpected_host_api("file_open");
    return MG_ERR_UNSUPPORTED;
}

#ifdef REED_KEYMAP_FIXTURE_STUB_HANDLE_CLOSE
mg_result_t handle_close(mg_handle_t handle)
{
    (void)handle;
    unexpected_host_api("handle_close");
    return MG_ERR_UNSUPPORTED;
}
#endif

mg_result_t object_read(mg_handle_t handle, void *buffer, usize length)
{
    (void)handle; (void)buffer; (void)length;
    unexpected_host_api("object_read");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_snapshot(mg_handle_t handle, char *data, usize capacity,
                          mg_file_lines_state_t *state)
{
    (void)handle; (void)data; (void)capacity; (void)state;
    unexpected_host_api("file_snapshot");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_replace(mg_handle_t handle, const void *data, usize length)
{
    (void)handle; (void)data; (void)length;
    unexpected_host_api("file_replace");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_create_contents(const char *path, const void *data,
                                 usize length, mg_handle_t *out_handle)
{
    (void)path; (void)data; (void)length; (void)out_handle;
    unexpected_host_api("file_create_contents");
    return MG_ERR_UNSUPPORTED;
}

bool command_expand_home_path_alloc(const char *input, bool allow_home,
                                    char **out_path)
{
    (void)input; (void)allow_home; (void)out_path;
    unexpected_host_api("command_expand_home_path_alloc");
    return false;
}

void command_path_release(char **path)
{
    (void)path;
    unexpected_host_api("command_path_release");
}

mg_result_t terminal_cursor_move(u32 row, u32 column)
{
    (void)row; (void)column;
    unexpected_host_api("terminal_cursor_move");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_write_styled(const void *buffer, usize length,
                                  mg_terminal_color_t foreground,
                                  mg_terminal_color_t background)
{
    (void)buffer; (void)length; (void)foreground; (void)background;
    unexpected_host_api("terminal_write_styled");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_get_size(mg_terminal_size_t *out_size)
{
    (void)out_size;
    unexpected_host_api("terminal_get_size");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_update_begin(void)
{
    unexpected_host_api("terminal_update_begin");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_update_end(void)
{
    unexpected_host_api("terminal_update_end");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_clear_screen(void)
{
    unexpected_host_api("terminal_clear_screen");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_read_key_event(u32 timeout_ms,
                                    mg_terminal_key_event_t *out_event)
{
    (void)timeout_ms; (void)out_event;
    unexpected_host_api("terminal_read_key_event");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_alternate_enter(void)
{
    unexpected_host_api("terminal_alternate_enter");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_alternate_leave(void)
{
    unexpected_host_api("terminal_alternate_leave");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_input_raw(bool enabled)
{
    (void)enabled;
    unexpected_host_api("terminal_input_raw");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_cursor_set_visible(bool visible)
{
    (void)visible;
    unexpected_host_api("terminal_cursor_set_visible");
    return MG_ERR_UNSUPPORTED;
}
