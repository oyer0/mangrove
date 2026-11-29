/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <fwcfg_display.h>

#define FW_CFG_SELECTOR_PORT 0x510U
#define FW_CFG_DATA_PORT 0x511U
#define FW_CFG_SIGNATURE 0x0000U
#define FW_CFG_ID 0x0001U
#define FW_CFG_FILE_DIR 0x0019U
#define FW_CFG_MAX_FILES 4096U
#define FW_CFG_FILE_NAME_SIZE 56U
#define GOP_RESOLUTION_DATA_LIMIT 32U

static const char GOP_RESOLUTION_FILE[] = "opt/mangrove/gop-resolution";

static void fwcfg_select(u16 selector)
{
    __asm__ volatile ("outw %0, %w1" : : "a"(selector),
                      "d"(FW_CFG_SELECTOR_PORT));
}

static u8 fwcfg_read_byte(void)
{
    u8 value;

    __asm__ volatile ("inb %w1, %0" : "=a"(value) :
                      "d"(FW_CFG_DATA_PORT));
    return value;
}

static u32 fwcfg_read_be32(void)
{
    u32 value = 0U;

    for (u32 index = 0U; index < 4U; index++)
        value = (value << 8) | fwcfg_read_byte();
    return value;
}

static u32 fwcfg_read_le32(void)
{
    u32 value = 0U;

    for (u32 index = 0U; index < 4U; index++)
        value |= (u32)fwcfg_read_byte() << (index * 8U);
    return value;
}

static bool fwcfg_has_qemu_signature(void)
{
    static const u8 signature[] = {'Q', 'E', 'M', 'U'};
    u32 interface_id;

    fwcfg_select(FW_CFG_SIGNATURE);
    for (usize index = 0U; index < sizeof(signature); index++) {
        if (fwcfg_read_byte() != signature[index])
            return false;
    }

    fwcfg_select(FW_CFG_ID);
    interface_id = fwcfg_read_le32();
    return (interface_id & 1U) != 0U;
}

static bool fwcfg_entry_name_matches(void)
{
    bool matches = true;
    const usize target_length = sizeof(GOP_RESOLUTION_FILE) - 1U;

    for (usize index = 0U; index < FW_CFG_FILE_NAME_SIZE; index++) {
        u8 actual = fwcfg_read_byte();
        u8 expected = index < target_length
            ? (u8)GOP_RESOLUTION_FILE[index] : 0U;

        if (actual != expected)
            matches = false;
    }
    return matches;
}

EFI_STATUS boot_fwcfg_gop_resolution(u32 *width, u32 *height)
{
    u8 data[GOP_RESOLUTION_DATA_LIMIT];
    u32 entry_count;

    if (!width || !height)
        return EFI_INVALID_PARAMETER;
    if (!fwcfg_has_qemu_signature())
        return EFI_NOT_FOUND;

    fwcfg_select(FW_CFG_FILE_DIR);
    entry_count = fwcfg_read_be32();
    if (entry_count > FW_CFG_MAX_FILES)
        return EFI_COMPROMISED_DATA;

    for (u32 entry = 0U; entry < entry_count; entry++) {
        u32 size = fwcfg_read_be32();
        u16 selector = (u16)((u16)fwcfg_read_byte() << 8);
        selector |= fwcfg_read_byte();
        (void)fwcfg_read_byte();
        (void)fwcfg_read_byte();
        if (fwcfg_entry_name_matches()) {
            if (!size || size > sizeof(data))
                return EFI_COMPROMISED_DATA;
            fwcfg_select(selector);
            for (u32 index = 0U; index < size; index++)
                data[index] = fwcfg_read_byte();
            return boot_parse_gop_resolution(data, size, width, height);
        }
    }

    return EFI_NOT_FOUND;
}
