/* SPDX-License-Identifier: GPL-3.0-or-later */
#if defined(RUNTIME_MG_FIRST)
#include <mg/types.h>
#endif
#if defined(RUNTIME_WCHAR_STDINT_FIRST)
#include <stdint.h>
#include <stddef.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif
#include <inttypes.h>
#include <limits.h>
#include <stdbool.h>
#include <stdarg.h>
#include <errno.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <wchar.h>
#include <assert.h>
#include <iso646.h>
#include <stdalign.h>
#include <stdnoreturn.h>
#if !defined(RUNTIME_MG_FIRST)
#include <mg/types.h>
#endif

struct layout_probe { char prefix; long member; };
alignas(32) static unsigned char aligned_header_probe;
noreturn static void noreturn_header_probe(void) { __builtin_trap(); }

#if defined(MANGROVE_HOST_ABI_TEST)
/* Windows x64 is LLP64/MS ABI; Mangrove's target ABI is checked separately
 * with the x86-64 ELF compiler. This host probe keeps the 32-bit-scalar
 * wchar_t contract while checking headers and runtime behavior natively. */
_Static_assert(sizeof(size_t) == 8 && sizeof(ptrdiff_t) == 8,
               "Windows x64 pointer-sized types");
_Static_assert(sizeof(long) == 4 && LONG_MIN == (-2147483647 - 1) &&
               LONG_MAX == 2147483647 && sizeof(unsigned long) == 4 &&
               ULONG_MAX == 4294967295UL,
               "Windows host uses LLP64 long widths");
_Static_assert(sizeof(int64_t) == 8 && sizeof(uint64_t) == 8,
               "fixed-width integers preserve Mangrove's 64-bit ranges");
_Static_assert(sizeof(time_t) == 8 && sizeof(clock_t) == 8 &&
               sizeof(fpos_t) == 8,
               "Mangrove time and file-position ranges remain 64-bit");
_Static_assert(sizeof(wchar_t) == 4 && WCHAR_MIN == (-2147483647 - 1) &&
               WCHAR_MAX == 2147483647 && (wchar_t)-1 < (wchar_t)0,
               "Mangrove signed 32-bit scalar wchar_t ABI");
_Static_assert(sizeof(struct layout_probe) == 8 &&
               offsetof(struct layout_probe, member) == 4,
               "Windows LLP64 layout");
_Static_assert(_Alignof(max_align_t) >= 8, "host max_align_t alignment");
_Static_assert(__alignof__(aligned_header_probe) >= 32,
               "alignas macro maps to the compiler keyword");
_Static_assert(MB_LEN_MAX == 4 && MB_CUR_MAX == 4,
               "fixed UTF-8 multibyte maximum");
_Static_assert(sizeof(wint_t) == 4 &&
               __builtin_types_compatible_p(wint_t, uint32_t),
               "Mangrove 32-bit wint_t ABI");
_Static_assert(WINT_MIN == 0U && WINT_MAX == UINT32_MAX,
               "Mangrove wint_t limits are independent of the host CRT");
_Static_assert(alignof(max_align_t) >= 8, "host stdalign operators");
#else
_Static_assert(__builtin_types_compatible_p(size_t, unsigned long), "size_t ABI");
_Static_assert(__builtin_types_compatible_p(ptrdiff_t, long), "ptrdiff_t ABI");
_Static_assert(__builtin_types_compatible_p(intptr_t, long), "intptr_t ABI");
_Static_assert(__builtin_types_compatible_p(uintptr_t, unsigned long), "uintptr_t ABI");
_Static_assert(__builtin_types_compatible_p(int64_t, long), "int64_t ABI");
_Static_assert(__builtin_types_compatible_p(uint64_t, unsigned long), "uint64_t ABI");
_Static_assert(__builtin_types_compatible_p(intmax_t, long), "intmax_t ABI");
_Static_assert(__builtin_types_compatible_p(uintmax_t, unsigned long), "uintmax_t ABI");
_Static_assert(__builtin_types_compatible_p(fpos_t, long), "fpos_t ABI");
_Static_assert(__builtin_types_compatible_p(u64, unsigned long long), "native u64 ABI");
_Static_assert(sizeof(size_t) == 8 && sizeof(ptrdiff_t) == 8, "LP64 widths");
_Static_assert(sizeof(long) == 8 && LONG_MIN == (-9223372036854775807L - 1L) &&
               LONG_MAX == 9223372036854775807L && sizeof(unsigned long) == 8 &&
               ULONG_MAX == 18446744073709551615UL,
               "Mangrove target uses LP64 long widths");
_Static_assert(sizeof(wchar_t) == 4 && WCHAR_MIN == (-2147483647 - 1) &&
               WCHAR_MAX == 2147483647 && (wchar_t)-1 < (wchar_t)0,
               "Mangrove target uses signed 32-bit scalar wchar_t");
_Static_assert(sizeof(wint_t) == 4 &&
               __builtin_types_compatible_p(wint_t, uint32_t) &&
               WINT_MIN == 0U && WINT_MAX == UINT32_MAX,
               "Mangrove target uses a 32-bit wint_t ABI");
_Static_assert(_Alignof(max_align_t) >= 16, "max_align_t alignment");
_Static_assert(__alignof__(aligned_header_probe) >= 32,
               "alignas macro maps to the compiler keyword");
_Static_assert(offsetof(struct layout_probe, member) == 8, "offsetof");
_Static_assert(sizeof(va_list) == 24, "x86-64 SysV va_list");
_Static_assert(sizeof(PRId64) == 3 && sizeof(PRIu64) == 3, "LP64 inttypes formats");
_Static_assert(sizeof(PRIu8) == 4 && sizeof(PRIu16) == 3, "promoted small unsigned formats");
_Static_assert(INT_MAX == 2147483647 && LONG_MAX == 9223372036854775807L,
               "integer limits");
_Static_assert(MB_LEN_MAX == 4 && MB_CUR_MAX == 4,
               "fixed UTF-8 multibyte maximum");
_Static_assert(__builtin_types_compatible_p(wint_t, __WINT_TYPE__),
               "wint_t compiler ABI");
_Static_assert(WCHAR_MIN == __WCHAR_MIN__ && WCHAR_MAX == __WCHAR_MAX__,
               "wchar_t limits match compiler ABI");
_Static_assert(WINT_MIN == __WINT_MIN__ && WINT_MAX == __WINT_MAX__,
               "wint_t limits match compiler ABI");
_Static_assert(__builtin_types_compatible_p(time_t, long), "time_t ABI");
_Static_assert(__builtin_types_compatible_p(clock_t, long), "clock_t ABI");
_Static_assert(sizeof(struct timespec) == 16, "timespec ABI");
_Static_assert(sizeof(struct tm) == 9 * sizeof(int), "struct tm layout");
_Static_assert(CLOCKS_PER_SEC == 1000L && TIME_UTC == 1, "time constants");
_Static_assert(alignof(max_align_t) >= 16, "stdalign operators");
#endif
_Static_assert(__STDC_VERSION_STDALIGN_H__ == 201112L &&
               __STDC_VERSION_STD_NORETURN_H__ == 201112L,
               "C11 language support headers");

static int copy_argument(int count, ...)
{
    va_list original, duplicate;
    int first, second;
    va_start(original, count);
    va_copy(duplicate, original);
    first = va_arg(original, int);
    second = va_arg(duplicate, int);
    va_end(duplicate);
    va_end(original);
    return first == second ? second : 0;
}

int main(void)
{
    bool value = true;
    int bits = 1 bitand 3;
    bits or_eq 2;
    if (!value) noreturn_header_probe();
    return value and (false == 0) and (bits == 3) and
           (copy_argument(0, 27) == 27) ? 0 : 1;
}
