/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Image-only compatibility definitions for the Windows exfatprogs build. */
#ifndef MANGROVE_WINDOWS_EXFAT_LINUX_FS_H
#define MANGROVE_WINDOWS_EXFAT_LINUX_FS_H

#include <stdint.h>

typedef uint8_t __u8;
typedef uint16_t __u16;
typedef uint32_t __u32;
typedef uint64_t __u64;
typedef int8_t __s8;
typedef int16_t __s16;
typedef int32_t __s32;
typedef int64_t __s64;
typedef uint16_t __le16;
typedef uint32_t __le32;
typedef uint64_t __le64;

#define BLKSSZGET 0x80041268
#define BLKDISCARD 0x1277
#define BLKSECDISCARD 0x127d
#define BLKZEROOUT 0x127f
#define BLKRRPART 0x1260

#endif
