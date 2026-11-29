/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <mangrove.h>
#include <mangrove_version.h>

#define main about_program_main
#include "../../userspace/about/main.c"
#undef main

static char captured[4096];
static usize captured_length;
static mg_terminal_capabilities_t capabilities = {
    .version = MG_TERMINAL_API_VERSION,
    .capabilities = MG_TERMINAL_CAP_INTERACTIVE_OUTPUT,
};
static struct {
    const char *text;
    usize length;
    usize end_offset;
    u32 row;
    u32 column;
    mg_terminal_color_t foreground;
    mg_terminal_color_t background;
} swatches[MG_TERMINAL_COLOR_COUNT];
static usize swatch_count;
static u32 output_row;
static u32 output_column;
static mg_terminal_size_t terminal_size = {
    .version = MG_TERMINAL_API_VERSION,
    .rows = 24U,
    .columns = 120U,
};

static void capture_position(const char *text, usize length)
{
    for (usize index = 0U; index < length; index++) {
        if (text[index] == '\n') {
            output_row++;
            output_column = 0U;
        } else if (text[index] == '\r') {
            output_column = 0U;
        } else {
            output_column++;
        }
    }
}

bool command_help_requested(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return false;
}

int command_print_help(const char *argv0)
{
    (void)argv0;
    return 1;
}

void command_usage_error(const char *argv0, const char *usage,
                         const char *option)
{
    (void)argv0;
    (void)usage;
    (void)option;
}

mg_result_t terminal_write_semantic(const void *buffer, usize length,
                                    mg_terminal_style_role_t role)
{
    (void)role;
    assert(buffer != NULL);
    assert(length < sizeof(captured) - captured_length);
    memcpy(captured + captured_length, buffer, length);
    captured_length += length;
    captured[captured_length] = '\0';
    capture_position((const char *)buffer, length);
    return (mg_result_t)length;
}

mg_result_t terminal_write_styled(const void *buffer, usize length,
                                  mg_terminal_color_t foreground,
                                  mg_terminal_color_t background)
{
    assert(swatch_count < MG_TERMINAL_COLOR_COUNT);
    swatches[swatch_count].text = (const char *)buffer;
    swatches[swatch_count].length = length;
    swatches[swatch_count].foreground = foreground;
    swatches[swatch_count].background = background;
    swatches[swatch_count].end_offset = captured_length + length;
    swatches[swatch_count].row = output_row;
    swatches[swatch_count].column = output_column;
    swatch_count++;
    assert(length < sizeof(captured) - captured_length);
    memcpy(captured + captured_length, buffer, length);
    captured_length += length;
    captured[captured_length] = '\0';
    capture_position((const char *)buffer, length);
    return (mg_result_t)length;
}

mg_result_t terminal_get_capabilities(
    mg_terminal_capabilities_t *out_capabilities)
{
    if (!out_capabilities) return MG_ERR_BAD_ARGUMENT;
    *out_capabilities = capabilities;
    return MG_OK;
}

mg_result_t terminal_get_size(mg_terminal_size_t *out_size)
{
    if (!out_size) return MG_ERR_BAD_ARGUMENT;
    *out_size = terminal_size;
    return MG_OK;
}

mg_result_t terminal_update_begin(void)
{
    return MG_OK;
}

mg_result_t terminal_update_end(void)
{
    return MG_OK;
}

mg_result_t process_get_identity(mg_identity_t *identity)
{
    (void)identity;
    return -1;
}

mg_result_t system_info(mg_system_info_t *info)
{
    (void)info;
    return -1;
}

mg_result_t memory_info(mg_system_memory_info_t *info)
{
    (void)info;
    return -1;
}

u64 uptime_ms(void)
{
    return 12000U;
}

int main(void)
{
    char *arguments[] = {"about", NULL};
    char expected_os[128];
    char expected_kernel[128];
    int length;

    assert(about_program_main(1, arguments) == 0);
    length = snprintf(expected_os, sizeof(expected_os), "OS      : %s %s\n",
                      MANGROVE_NAME, MANGROVE_VERSION);
    assert(length >= 0 && (usize)length < sizeof(expected_os));
    assert(strstr(captured, expected_os) != NULL);
    assert(strstr(captured, "Mangrove: ") == NULL);

    length = snprintf(expected_kernel, sizeof(expected_kernel),
                      "Kernel  : %s %s\n", PITH_NAME, MANGROVE_VERSION);
    assert(length >= 0 && (usize)length < sizeof(expected_kernel));
    assert(strstr(captured, expected_kernel) != NULL);
    assert(strstr(captured, "Shell   : Shoot\n") != NULL);
    assert(strstr(captured, "Uptime  : 00:00:12\n") != NULL);
    assert(strcmp(about_logo[0], "                      yyg@$,") == 0);
    assert(swatch_count == MG_TERMINAL_COLOR_COUNT);
    assert(captured[swatches[7].end_offset] == '\n');
    assert(captured[swatches[15].end_offset] == '\n');
    for (usize index = 0U; index < MG_TERMINAL_COLOR_COUNT; index++) {
        assert(swatches[index].text != NULL);
        assert(strcmp(swatches[index].text, "  ") == 0);
        assert(swatches[index].foreground == (mg_terminal_color_t)index);
        assert(swatches[index].background == (mg_terminal_color_t)index);
        assert(swatches[index].column == 42U + (index % 8U) * 2U);
        assert(swatches[index].row == 5U + index / 8U);
    }
    assert(output_row == ABOUT_LOGO_LINES && output_column == 0U);

    /* Redirected output retains the system information without decorative
     * color blocks or terminal-control requests. */
    memset(captured, 0, sizeof(captured));
    captured_length = 0U;
    swatch_count = 0U;
    output_row = output_column = 0U;
    capabilities.capabilities = 0U;
    assert(about_program_main(1, arguments) == 0);
    assert(swatch_count == 0U);
    assert(strstr(captured, "OS      : ") != NULL);
    assert(strstr(captured, "[]") == NULL);

    /* A narrow interactive terminal stacks the complete palette below the
     * logo and information block and reduces each swatch to one cell. */
    memset(captured, 0, sizeof(captured));
    captured_length = 0U;
    swatch_count = 0U;
    output_row = output_column = 0U;
    capabilities.capabilities = MG_TERMINAL_CAP_INTERACTIVE_OUTPUT;
    terminal_size.columns = 12U;
    assert(about_program_main(1, arguments) == 0);
    assert(swatch_count == MG_TERMINAL_COLOR_COUNT);
    assert(swatches[0].row >= ABOUT_LOGO_LINES + 1U);
    assert(swatches[0].column == 0U && swatches[8].column == 0U);
    for (usize index = 0U; index < MG_TERMINAL_COLOR_COUNT; index++)
        assert(swatches[index].length == 1U);
    assert(output_row > swatches[15].row);

    memset(captured, 0, sizeof(captured));
    captured_length = 0U;
    swatch_count = 0U;
    output_row = output_column = 0U;
    terminal_size.columns = 8U;
    assert(about_program_main(1, arguments) == 0);
    assert(swatch_count == MG_TERMINAL_COLOR_COUNT);
    assert(swatches[7].column == 7U && swatches[15].column == 7U);
    for (usize index = 0U; index < MG_TERMINAL_COLOR_COUNT; index++)
        assert(swatches[index].length == 1U);

    memset(captured, 0, sizeof(captured));
    captured_length = 0U;
    swatch_count = 0U;
    output_row = output_column = 0U;
    terminal_size.columns = 16U;
    assert(about_program_main(1, arguments) == 0);
    assert(swatch_count == MG_TERMINAL_COLOR_COUNT);
    assert(swatches[7].column == 14U && swatches[15].column == 14U);
    assert(swatches[8].row == swatches[7].row + 1U);
    for (usize index = 0U; index < MG_TERMINAL_COLOR_COUNT; index++)
        assert(swatches[index].length == 2U);

    memset(captured, 0, sizeof(captured));
    captured_length = 0U;
    swatch_count = 0U;
    output_row = output_column = 0U;
    terminal_size.columns = 7U;
    assert(about_program_main(1, arguments) == 0);
    assert(swatch_count == 0U);
    assert(output_row == ABOUT_LOGO_LINES && output_column == 0U);
    return 0;
}
