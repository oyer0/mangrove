/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <fwcfg_display.h>

#define GOP_RESOLUTION_DATA_LIMIT 32U

EFI_STATUS boot_parse_gop_resolution(const u8 *data, usize size,
                                     u32 *width, u32 *height)
{
    u32 values[2] = {0U, 0U};
    u32 component = 0U;
    usize digits[2] = {0U, 0U};
    bool separator_seen = false;

    if (!data || !width || !height || !size ||
        size > GOP_RESOLUTION_DATA_LIMIT)
        return EFI_INVALID_PARAMETER;

    for (usize index = 0U; index < size; index++) {
        u8 byte = data[index];

        if (!byte || byte == '\r' || byte == '\n') {
            for (usize tail = index; tail < size; tail++) {
                if (data[tail] && data[tail] != '\r' && data[tail] != '\n')
                    return EFI_COMPROMISED_DATA;
            }
            break;
        }
        if (byte == 'x' && component == 0U && !separator_seen) {
            separator_seen = true;
            component = 1U;
            continue;
        }
        if (byte < '0' || byte > '9' ||
            (digits[component] == 0U && byte == '0'))
            return EFI_COMPROMISED_DATA;
        values[component] = values[component] * 10U + (u32)(byte - '0');
        digits[component]++;
        if (digits[component] > 4U || values[component] > 8192U)
            return EFI_COMPROMISED_DATA;
    }

    if (!separator_seen || digits[0] < 3U || digits[1] < 3U ||
        values[0] < 100U || values[1] < 100U ||
        values[0] > 8192U || values[1] > 8192U)
        return EFI_COMPROMISED_DATA;

    *width = values[0];
    *height = values[1];
    return EFI_SUCCESS;
}
