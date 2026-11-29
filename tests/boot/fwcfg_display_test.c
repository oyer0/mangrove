/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <fwcfg_display.h>

static void test_valid_resolution(void)
{
    static const u8 exact[] = "1920x1080";
    static const u8 with_line_end[] = "1600x900\r\n";
    u32 width = 0U;
    u32 height = 0U;

    assert(boot_parse_gop_resolution(exact, sizeof(exact),
                                     &width, &height) == EFI_SUCCESS);
    assert(width == 1920U && height == 1080U);
    assert(boot_parse_gop_resolution(with_line_end, sizeof(with_line_end),
                                     &width, &height) == EFI_SUCCESS);
    assert(width == 1600U && height == 900U);
}

static void test_invalid_resolution_is_rejected(void)
{
    static const u8 no_separator[] = "19201080";
    static const u8 missing_height[] = "1920x";
    static const u8 trailing_data[] = "1920x1080junk";
    static const u8 zero_dimension[] = "1920x0";
    static const u8 too_large[] = "8193x1080";
    static const u8 too_small[] = "99x1080";
    u32 width = 7U;
    u32 height = 9U;

    assert(boot_parse_gop_resolution(no_separator, sizeof(no_separator),
                                     &width, &height) == EFI_COMPROMISED_DATA);
    assert(boot_parse_gop_resolution(missing_height, sizeof(missing_height),
                                     &width, &height) == EFI_COMPROMISED_DATA);
    assert(boot_parse_gop_resolution(trailing_data, sizeof(trailing_data),
                                     &width, &height) == EFI_COMPROMISED_DATA);
    assert(boot_parse_gop_resolution(zero_dimension, sizeof(zero_dimension),
                                     &width, &height) == EFI_COMPROMISED_DATA);
    assert(boot_parse_gop_resolution(too_large, sizeof(too_large),
                                     &width, &height) == EFI_COMPROMISED_DATA);
    assert(boot_parse_gop_resolution(too_small, sizeof(too_small),
                                     &width, &height) == EFI_COMPROMISED_DATA);
    assert(boot_parse_gop_resolution(NULL, 0U,
                                     &width, &height) == EFI_INVALID_PARAMETER);
    assert(width == 7U && height == 9U);
}

int main(void)
{
    test_valid_resolution();
    test_invalid_resolution_is_rejected();
    puts("QEMU fw_cfg GOP resolution parsing: PASS");
    return 0;
}
