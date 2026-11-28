/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(long double) == 16 && LDBL_MANT_DIG == 64 &&
               LDBL_MAX_EXP == 16384,
               "test record formatting requires x86-64 x87 extended values");

/* Format x87 values from their stored bits. Some Windows CRTs interpret the
 * long-double varargs format as binary64 even when the compiler uses x87. */
static inline const char *mg_test_x87_hex(long double value)
{
    static char buffers[8][64];
    static unsigned next_buffer;
    unsigned char raw[sizeof value];
    uint64_t significand;
    uint16_t sign_exponent;
    unsigned exponent;
    uint64_t fraction;
    int negative;
    char *buffer = buffers[next_buffer++ & 7U];

    memcpy(raw, &value, sizeof raw);
    memcpy(&significand, raw, sizeof significand);
    memcpy(&sign_exponent, raw + sizeof significand, sizeof sign_exponent);
    exponent = sign_exponent & 0x7fffU;
    negative = (sign_exponent & 0x8000U) != 0;

    if (exponent == 0x7fffU) {
        if (significand == UINT64_C(0x8000000000000000))
            (void)snprintf(buffer, sizeof buffers[0], "%sinf",
                           negative ? "-" : "");
        else
            (void)snprintf(buffer, sizeof buffers[0], "%snan",
                           negative ? "-" : "");
        return buffer;
    }
    if (exponent == 0 && significand == 0) {
        (void)snprintf(buffer, sizeof buffers[0], "%s0x0p+0",
                       negative ? "-" : "");
        return buffer;
    }

    fraction = significand << 1;
    if (exponent == 0 && !(significand & UINT64_C(0x8000000000000000)))
        (void)snprintf(buffer, sizeof buffers[0],
                       "%s0x0.%016llxp-16382", negative ? "-" : "",
                       (unsigned long long)fraction);
    else {
        int unbiased = exponent ? (int)exponent - 16383 : -16382;
        (void)snprintf(buffer, sizeof buffers[0],
                       "%s0x1.%016llxp%+d", negative ? "-" : "",
                       (unsigned long long)fraction, unbiased);
    }
    return buffer;
}
