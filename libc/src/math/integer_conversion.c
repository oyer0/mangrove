/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "math_private.h"
#include <fenv.h>
#include <limits.h>
#include <math.h>

#if defined(MANGROVE_HOST_LP64_TEST)
_Static_assert(sizeof(int64_t) == sizeof(long long),
               "LP64 math host adapters require 64-bit integer results");
#else
_Static_assert(sizeof(long) == sizeof(long long),
               "Mangrove's x86-64 integer rounding ABI is LP64");
_Static_assert(LONG_MIN == LLONG_MIN && LONG_MAX == LLONG_MAX,
               "Mangrove's long and long long ranges must match");
#endif

static long long mg_integer_round(long double value, int current_mode)
{
    int category = __mg_fpclassifyl(value);
    if (category == FP_NAN || category == FP_INFINITE) {
        (void)feraiseexcept(FE_INVALID);
        return 0;
    }

    long double rounded = current_mode ? rintl(value) : roundl(value);
    if (rounded < (long double)LLONG_MIN ||
        rounded > (long double)LLONG_MAX) {
        (void)feraiseexcept(FE_INVALID);
        return 0;
    }
    return (long long)rounded;
}

#if defined(MANGROVE_HOST_LP64_TEST)
#define MG_HOST_INTEGER_ROUND(suffix, type) \
int64_t __mg_host_lrint##suffix(type value) \
{ return (int64_t)mg_integer_round((long double)value, 1); } \
int64_t __mg_host_lround##suffix(type value) \
{ return (int64_t)mg_integer_round((long double)value, 0); }
#else
#define MG_HOST_INTEGER_ROUND(suffix, type)
#endif

#define MG_INTEGER_ROUND(suffix, type) \
long lrint##suffix(type value) \
{ return (long)mg_integer_round((long double)value, 1); } \
long long llrint##suffix(type value) \
{ return mg_integer_round((long double)value, 1); } \
long lround##suffix(type value) \
{ return (long)mg_integer_round((long double)value, 0); } \
long long llround##suffix(type value) \
{ return mg_integer_round((long double)value, 0); } \
MG_HOST_INTEGER_ROUND(suffix, type)

MG_INTEGER_ROUND(f, float)
MG_INTEGER_ROUND(, double)
MG_INTEGER_ROUND(l, long double)
