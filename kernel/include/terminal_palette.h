/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <terminal_colors.h>
#include <types.h>

/* The only logical-color-to-framebuffer mapping.  Userspace sees the
 * logical enum, never these pixel values.  The fixed system console uses a
 * black background; light gray is the default foreground and Mangrove green
 * remains available as a palette entry. */
static const u32 terminal_palette_rgb[TERMINAL_COLOR_COUNT] = {
    [TERMINAL_COLOR_BLACK]           = 0x000000U,
    [TERMINAL_COLOR_RED]             = 0x800000U,
    [TERMINAL_COLOR_GREEN]           = 0x008000U,
    [TERMINAL_COLOR_YELLOW]          = 0x808000U,
    [TERMINAL_COLOR_BLUE]            = 0x000080U,
    [TERMINAL_COLOR_MAGENTA]         = 0x800080U,
    [TERMINAL_COLOR_CYAN]            = 0x008080U,
    [TERMINAL_COLOR_LIGHT_GRAY]      = 0xC0C0C0U,
    [TERMINAL_COLOR_DARK_GRAY]       = 0x808080U,
    [TERMINAL_COLOR_BRIGHT_RED]      = 0xFF0000U,
    [TERMINAL_COLOR_BRIGHT_GREEN]    = 0x00FF00U,
    [TERMINAL_COLOR_BRIGHT_YELLOW]   = 0xFFFF00U,
    [TERMINAL_COLOR_BRIGHT_BLUE]     = 0x0000FFU,
    [TERMINAL_COLOR_BRIGHT_MAGENTA]  = 0xFF00FFU,
    [TERMINAL_COLOR_BRIGHT_CYAN]     = 0x00FFFFU,
    [TERMINAL_COLOR_WHITE]           = 0xFFFFFFU,
};
