/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int *probe_errno_location(void);
extern long probe_strtol(const char *, char **, int);
extern unsigned long probe_strtoul(const char *, char **, int);
extern long long probe_strtoll(const char *, char **, int);
extern unsigned long long probe_strtoull(const char *, char **, int);
extern intmax_t probe_strtoimax(const char *, char **, int);
extern uintmax_t probe_strtoumax(const char *, char **, int);
#ifdef MANGROVE_WINDOWS_HOST_TEST
extern int64_t probe_lp64_strtol(const char *, char **, int);
extern uint64_t probe_lp64_strtoul(const char *, char **, int);
#endif
extern void probe_qsort(void *, size_t, size_t, int (*)(const void *, const void *));
extern void *probe_bsearch(const void *, const void *, size_t, size_t,
                           int (*)(const void *, const void *));
extern int probe_rand(void);
extern void probe_srand(unsigned int);
extern int probe_system(const char *);
extern char *probe_getenv(const char *);

extern int probe_isalnum(int), probe_isalpha(int), probe_isblank(int);
extern int probe_iscntrl(int), probe_isdigit(int), probe_isgraph(int);
extern int probe_islower(int), probe_isprint(int), probe_ispunct(int);
extern int probe_isspace(int), probe_isupper(int), probe_isxdigit(int);
extern int probe_tolower(int), probe_toupper(int);

#ifdef MANGROVE_WINDOWS_HOST_TEST
/* Mangrove follows its POSIX errno values, which differ from the Windows CRT. */
#define MANGROVE_ENOSYS 38
#else
#define MANGROVE_ENOSYS ENOSYS
#endif

static void report_conversion_mismatch(const char *function, const char *text,
                                       int base, long long host_value,
                                       const char *host_end, int host_error,
                                       long long target_value,
                                       const char *target_end, int target_error)
{
    fprintf(stderr,
            "%s mismatch: input=%s base=%d host=%lld end=%td errno=%d "
            "Mangrove=%lld end=%td errno=%d\n",
            function, text, base, host_value, host_end - text, host_error,
            target_value, target_end - text, target_error);
    abort();
}

static int compare_int(const void *left, const void *right)
{
    int a = *(const int *)left, b = *(const int *)right;
    return (a > b) - (a < b);
}

static void compare_signed(const char *text, int base)
{
    char *host_end, *target_end;
#ifdef MANGROVE_WINDOWS_HOST_TEST
    long long host_value, target_value;
    errno = 0;
    host_value = strtoll(text, &host_end, base);
    int host_error = errno;
    *probe_errno_location() = 0;
    target_value = (long long)probe_lp64_strtol(text, &target_end, base);
    int target_error = *probe_errno_location();
    assert(target_value == probe_strtoll(text, NULL, base));
    if (host_value != target_value || host_end - text != target_end - text ||
        host_error != target_error)
        report_conversion_mismatch("LP64 strtol", text, base, host_value, host_end,
                                   host_error, target_value, target_end,
                                   target_error);
#else
    long host_value, target_value;
    errno = 0;
    host_value = strtol(text, &host_end, base);
    int host_error = errno;
    *probe_errno_location() = 0;
    target_value = probe_strtol(text, &target_end, base);
    int target_error = *probe_errno_location();
    if (host_value != target_value || host_end - text != target_end - text ||
        host_error != target_error)
        report_conversion_mismatch("strtol", text, base, host_value, host_end,
                                   host_error, target_value, target_end,
                                   target_error);
#endif
    assert(host_value == target_value && host_end - text == target_end - text);
    assert(host_error == *probe_errno_location());
}

static void compare_unsigned(const char *text, int base)
{
    char *host_end, *target_end;
#ifdef MANGROVE_WINDOWS_HOST_TEST
    unsigned long long host_value, target_value;
    errno = 0;
    host_value = strtoull(text, &host_end, base);
    int host_error = errno;
    *probe_errno_location() = 0;
    target_value = (unsigned long long)probe_lp64_strtoul(text, &target_end, base);
    int target_error = *probe_errno_location();
    assert(target_value == probe_strtoull(text, NULL, base));
    if (host_value != target_value || host_end - text != target_end - text ||
        host_error != target_error) {
        /* The Windows UCRT returns the truncated low bits for a negative
         * magnitude that overflows strtoull, despite documenting ULLONG_MAX
         * for overflow. Keep the target assertion tied to the documented
         * conversion result instead of treating that host quirk as Mangrove's
         * oracle. */
        if (text[0] == '-' && host_error == ERANGE &&
            host_value != ULLONG_MAX) {
            assert(target_value == ULLONG_MAX &&
                   host_end - text == target_end - text &&
                   target_error == ERANGE);
            return;
        }
        report_conversion_mismatch("LP64 strtoul", text, base,
                                   (long long)host_value, host_end, host_error,
                                   (long long)target_value, target_end,
                                   target_error);
    }
#else
    unsigned long host_value, target_value;
    errno = 0;
    host_value = strtoul(text, &host_end, base);
    int host_error = errno;
    *probe_errno_location() = 0;
    target_value = probe_strtoul(text, &target_end, base);
    int target_error = *probe_errno_location();
    if (host_value != target_value || host_end - text != target_end - text ||
        host_error != target_error)
        report_conversion_mismatch("strtoul", text, base,
                                   (long long)host_value, host_end, host_error,
                                   (long long)target_value, target_end,
                                   target_error);
#endif
    assert(host_value == target_value && host_end - text == target_end - text);
    assert(host_error == *probe_errno_location());
}

#ifdef MANGROVE_WINDOWS_HOST_TEST
/* Windows x64 uses 32-bit long. Keep direct strtol/strtoul differential
 * checks at the host width while strtoll/strtoull cover Mangrove's 64-bit
 * conversion range on this host. */
static void compare_windows_long(const char *text, int base)
{
    char *host_end, *target_end;
    errno = 0;
    long host_value = strtol(text, &host_end, base);
    int host_error = errno;
    *probe_errno_location() = 0;
    long target_value = probe_strtol(text, &target_end, base);
    int target_error = *probe_errno_location();
    if (host_value != target_value || host_end - text != target_end - text ||
        host_error != target_error)
        report_conversion_mismatch("Windows strtol", text, base,
                                   host_value, host_end, host_error,
                                   target_value, target_end, target_error);
    assert(host_value == target_value && host_end - text == target_end - text);
    assert(host_error == *probe_errno_location());
}

static void compare_windows_ulong(const char *text, int base)
{
    char *host_end, *target_end;
    errno = 0;
    unsigned long host_value = strtoul(text, &host_end, base);
    int host_error = errno;
    *probe_errno_location() = 0;
    unsigned long target_value = probe_strtoul(text, &target_end, base);
    int target_error = *probe_errno_location();
    if (host_value != target_value || host_end - text != target_end - text ||
        host_error != target_error)
        report_conversion_mismatch("Windows strtoul", text, base,
                                   (long long)host_value, host_end, host_error,
                                   (long long)target_value, target_end,
                                   target_error);
    assert(host_value == target_value && host_end - text == target_end - text);
    assert(host_error == *probe_errno_location());
}

static void check_windows_ulong_negative_overflow(void)
{
    static const char text[] = "-9223372036854775809";
    char *end;
    *probe_errno_location() = 0;
    unsigned long value = probe_strtoul(text, &end, 0);
    assert(value == ULONG_MAX && end - text == (ptrdiff_t)strlen(text) &&
           *probe_errno_location() == ERANGE);
}

static void check_lp64_ulong_negative_overflow(void)
{
    /* A negative magnitude larger than UINT64_MAX still overflows the
     * unsigned conversion. This fixed-width oracle checks Mangrove's LP64
     * contract independently of Windows' 32-bit unsigned long. */
    static const char text[] = "-18446744073709551616";
    char *end;
    *probe_errno_location() = 0;
    uint64_t value = probe_lp64_strtoul(text, &end, 10);
    assert(value == UINT64_MAX && end - text == (ptrdiff_t)strlen(text) &&
           *probe_errno_location() == ERANGE);
}

static void check_lp64_long_boundaries(void)
{
    static const struct {
        const char *text;
        int64_t expected;
    } cases[] = {
        { "9223372036854775807", INT64_MAX },
        { "-9223372036854775808", INT64_MIN },
        { "9223372036854775808", INT64_MAX },
        { "-9223372036854775809", INT64_MIN }
    };
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++) {
        char *end;
        *probe_errno_location() = 0;
        int64_t actual = probe_lp64_strtol(cases[index].text, &end, 10);
        assert(actual == cases[index].expected &&
               end - cases[index].text == (ptrdiff_t)strlen(cases[index].text));
        assert(*probe_errno_location() ==
               (index < 2U ? 0 : ERANGE));
    }
}
#endif

int main(void)
{
    static const char *const values[] = {
        "0", "00", "09", "123xyz", "  -0x7f!", "+077tail",
        "0XfFz", "no digits", "9223372036854775808",
        "-9223372036854775809", "9223372036854775807",
        "-9223372036854775808", "18446744073709551615",
        "18446744073709551616", "-18446744073709551615",
        "-18446744073709551616"
    };
    static const int bases[] = { 0, 2, 8, 10, 16, 36 };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++)
        for (size_t j = 0; j < sizeof(bases) / sizeof(bases[0]); j++) {
            compare_signed(values[i], bases[j]);
            compare_unsigned(values[i], bases[j]);
#ifdef MANGROVE_WINDOWS_HOST_TEST
            compare_windows_long(values[i], bases[j]);
#endif
        }

#ifdef MANGROVE_WINDOWS_HOST_TEST
    /* Windows x64 has 32-bit unsigned long. Keep this host-width differential
     * set within the CRT's well-defined conversion cases; Windows UCRT returns
     * a truncated value for a negative magnitude beyond ULONG_MAX. Mangrove's
     * actual x86-64 ELF target has 64-bit unsigned long and is covered by the
     * strtoull differential set above plus the ELF ABI probe. */
    static const char *const windows_ulong_values[] = {
        "0", "-1", "-0x7f!", "+077tail", "4294967295", "4294967296",
        "123xyz"
    };
    for (size_t i = 0; i < sizeof(windows_ulong_values) /
                             sizeof(windows_ulong_values[0]); i++)
        for (size_t j = 0; j < sizeof(bases) / sizeof(bases[0]); j++)
            compare_windows_ulong(windows_ulong_values[i], bases[j]);
    check_windows_ulong_negative_overflow();
    check_lp64_ulong_negative_overflow();
    check_lp64_long_boundaries();
#endif

    *probe_errno_location() = 0;
    assert(probe_strtol("17", NULL, 1) == 0 &&
           *probe_errno_location() == EINVAL);
    errno = 0;
    assert(probe_strtoll("9223372036854775808", NULL, 10) == LLONG_MAX &&
           *probe_errno_location() == ERANGE);
    assert(probe_strtoull("18446744073709551616", NULL, 10) == ULLONG_MAX &&
           *probe_errno_location() == ERANGE);
    assert(probe_strtoimax("-9223372036854775808", NULL, 10) == INTMAX_MIN);
    assert(probe_strtoumax("18446744073709551615", NULL, 10) == UINTMAX_MAX);

    for (int c = -1; c <= 255; c++) {
        assert(!!probe_isalnum(c) == !!isalnum(c));
        assert(!!probe_isalpha(c) == !!isalpha(c));
        assert(!!probe_isblank(c) == !!isblank(c));
        assert(!!probe_iscntrl(c) == !!iscntrl(c));
        assert(!!probe_isdigit(c) == !!isdigit(c));
        assert(!!probe_isgraph(c) == !!isgraph(c));
        assert(!!probe_islower(c) == !!islower(c));
        assert(!!probe_isprint(c) == !!isprint(c));
        assert(!!probe_ispunct(c) == !!ispunct(c));
        assert(!!probe_isspace(c) == !!isspace(c));
        assert(!!probe_isupper(c) == !!isupper(c));
        assert(!!probe_isxdigit(c) == !!isxdigit(c));
        assert(probe_tolower(c) == tolower(c));
        assert(probe_toupper(c) == toupper(c));
    }

    int values_to_sort[] = { 7, -3, 7, INT_MIN, 0, INT_MAX, -3 };
    probe_qsort(values_to_sort,
                sizeof(values_to_sort) / sizeof(values_to_sort[0]),
                sizeof(values_to_sort[0]), compare_int);
    for (size_t i = 1; i < sizeof(values_to_sort) / sizeof(values_to_sort[0]); i++)
        assert(values_to_sort[i - 1] <= values_to_sort[i]);
    int key = 7;
    assert(probe_bsearch(&key, values_to_sort,
        sizeof(values_to_sort) / sizeof(values_to_sort[0]),
        sizeof(values_to_sort[0]), compare_int) != NULL);

    probe_srand(1);
    assert(probe_rand() == 16838 && probe_rand() == 5758 &&
           probe_rand() == 10113);
    assert(probe_system(NULL) == 0);
    *probe_errno_location() = 0;
    assert(probe_system("true") == -1 &&
           *probe_errno_location() == MANGROVE_ENOSYS);
    assert(probe_getenv("PATH") == NULL);
    assert(probe_getenv(NULL) == NULL);
    return 0;
}
