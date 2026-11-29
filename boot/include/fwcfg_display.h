/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <uefi.h>

/* Reads the optional QEMU opt/mangrove/gop-resolution fw_cfg entry. */
EFI_STATUS boot_fwcfg_gop_resolution(u32 *width, u32 *height);

/* Parses WIDTHxHEIGHT firmware-config data, allowing a trailing line ending. */
EFI_STATUS boot_parse_gop_resolution(const u8 *data, usize size,
                                     u32 *width, u32 *height);
