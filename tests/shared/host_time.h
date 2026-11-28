/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>

static inline bool host_monotonic_time_ns(uint64_t *nanoseconds)
{
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    if (!nanoseconds || !QueryPerformanceFrequency(&frequency) ||
        !QueryPerformanceCounter(&counter) || frequency.QuadPart <= 0 ||
        counter.QuadPart < 0)
        return false;

    uint64_t ticks = (uint64_t)counter.QuadPart;
    uint64_t ticks_per_second = (uint64_t)frequency.QuadPart;
    uint64_t seconds = ticks / ticks_per_second;
    uint64_t remainder = ticks % ticks_per_second;
    if (seconds >= UINT64_MAX / 1000000000U)
        return false;
    uint64_t fraction = (uint64_t)(((__uint128_t)remainder * 1000000000U) /
                                   ticks_per_second);
    *nanoseconds = seconds * 1000000000U + fraction;
    return true;
}
#else
#include <time.h>

static inline bool host_monotonic_time_ns(uint64_t *nanoseconds)
{
    struct timespec now;
    if (!nanoseconds || clock_gettime(CLOCK_MONOTONIC, &now) != 0 ||
        now.tv_sec < 0 || now.tv_nsec < 0 || now.tv_nsec >= 1000000000L)
        return false;

    uint64_t seconds = (uint64_t)now.tv_sec;
    if (seconds >= UINT64_MAX / 1000000000U)
        return false;
    *nanoseconds = seconds * 1000000000U + (uint64_t)now.tv_nsec;
    return true;
}
#endif

static inline bool host_monotonic_time_ms(uint64_t *milliseconds)
{
    uint64_t nanoseconds;
    if (!milliseconds || !host_monotonic_time_ns(&nanoseconds))
        return false;
    *milliseconds = nanoseconds / 1000000U;
    return true;
}
