/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Reed's pixel fixture never performs filesystem, command-path or app I/O. */
#include <stdio.h>
#include <stdlib.h>
#include <mg/error.h>
#include <mg/filesystem.h>
#include <mg/terminal.h>
#include "../../userspace/common/app_directory.h"
#include "../../userspace/common/path.h"

static void unexpected_render_fixture_api(const char *name)
{
    fprintf(stderr, "unexpected filesystem or application call in Reed pixel fixture: %s\n",
            name);
    abort();
}

mg_result_t app_directory_path(mg_app_directory_kind_t kind,
                               const char *application, char *path,
                               usize capacity)
{
    (void)kind; (void)application; (void)path; (void)capacity;
    unexpected_render_fixture_api("app_directory_path");
    return MG_ERR_UNSUPPORTED;
}

bool result_is_error(mg_result_t result)
{
    (void)result;
    unexpected_render_fixture_api("result_is_error");
    return true;
}

const char *error_string(mg_result_t error)
{
    (void)error;
    unexpected_render_fixture_api("error_string");
    return "unexpected fixture API call";
}

mg_result_t path_info(const char *path, mg_path_info_t *info)
{
    (void)path; (void)info;
    unexpected_render_fixture_api("path_info");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_open(const char *path, u32 flags)
{
    (void)path; (void)flags;
    unexpected_render_fixture_api("file_open");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_snapshot(mg_handle_t handle, char *data, usize capacity,
                          mg_file_lines_state_t *state)
{
    (void)handle; (void)data; (void)capacity; (void)state;
    unexpected_render_fixture_api("file_snapshot");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_replace(mg_handle_t handle, const void *data, usize length)
{
    (void)handle; (void)data; (void)length;
    unexpected_render_fixture_api("file_replace");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t file_create_contents(const char *path, const void *data,
                                 usize length, mg_handle_t *handle)
{
    (void)path; (void)data; (void)length; (void)handle;
    unexpected_render_fixture_api("file_create_contents");
    return MG_ERR_UNSUPPORTED;
}

bool command_expand_home_path_alloc(const char *input, bool allow_home,
                                    char **out_path)
{
    (void)input; (void)allow_home; (void)out_path;
    unexpected_render_fixture_api("command_expand_home_path_alloc");
    return false;
}

void command_path_release(char **path)
{
    (void)path;
    unexpected_render_fixture_api("command_path_release");
}

mg_result_t terminal_alternate_enter(void)
{
    unexpected_render_fixture_api("terminal_alternate_enter");
    return MG_ERR_UNSUPPORTED;
}

mg_result_t terminal_alternate_leave(void)
{
    unexpected_render_fixture_api("terminal_alternate_leave");
    return MG_ERR_UNSUPPORTED;
}

int say_main(int argc, char **argv)
{
    (void)argc; (void)argv;
    unexpected_render_fixture_api("say_main");
    return -1;
}
