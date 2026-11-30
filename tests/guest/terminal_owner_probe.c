/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Test-only app. Drive a Ring 3 exception while holding the alternate screen. */
#include <mangrove.h>
#include <mg/terminal.h>
#include <stdio.h>
#include <string.h>

static int own_screen(void)
{
    mg_terminal_key_event_t event;

    if (terminal_alternate_enter() != MG_OK || terminal_input_raw(true) != MG_OK)
        return 1;
    puts("alternate owner ready");
    do {
        if (terminal_read_key_event(MG_TERMINAL_WAIT_FOREVER, &event) != MG_OK)
            return 1;
    } while (!mg_terminal_key_event_actionable(&event) || event.codepoint != 'x');

    __asm__ volatile("ud2");
    return 1;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "owner")) return own_screen();

    const char *const child_argv[] = {"/bin/terminal-owner-probe", "owner"};
    mg_result_t child = process_spawn_argv(child_argv, 2);
    i32 status;

    if (child <= 0 || process_wait(child, &status) != MG_OK ||
        handle_close(child) != MG_OK || status != MG_PROCESS_STATUS_CRASHED) {
        puts("terminal-owner-probe: FAIL");
        return 1;
    }
    puts("terminal-owner-probe: PASS owner crashed");
    return 0;
}
