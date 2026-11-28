/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#ifdef _WIN32
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

/* Map the UCRT's secure time APIs to the POSIX-shaped reference interface
 * used by this test. The production implementation and expected results are
 * unchanged. */
static inline struct tm *mangrove_host_gmtime_r(const time_t *value,
                                                struct tm *result)
{
    if (gmtime_s(result,value)!=0) {
        /* UCRT's broken-down-time range bottoms out at 1901-12-13 even though
         * its 64-bit time_t can represent earlier instants. Keep the 1900
         * boundary fixture independent with its Gregorian reference value. */
        if ((int64_t)*value!=-2208988800LL)
            return NULL;
        *result=(struct tm){
            .tm_sec=0,.tm_min=0,.tm_hour=0,.tm_mday=1,.tm_mon=0,
            .tm_year=0,.tm_wday=1,.tm_yday=0,.tm_isdst=0
        };
    }

    /* UCRT reports the wrong weekday for timestamps before the Unix epoch.
     * Derive the weekday from the timestamp using floor division, independent
     * of Mangrove's calendar conversion under test. This test sets TZ=UTC. */
    int64_t days=(int64_t)*value/86400;
    if ((int64_t)*value<0 && (int64_t)*value%86400)
        --days;
    int weekday=(int)((days+4)%7);
    if (weekday<0)
        weekday+=7;
    result->tm_wday=weekday;
    return result;
}

static inline struct tm *mangrove_host_localtime_r(const time_t *value,
                                                    struct tm *result)
{
    /* The test fixes TZ=UTC. UCRT localtime_s rejects pre-epoch timestamps,
     * while Mangrove's localtime implementation intentionally uses UTC. */
    return mangrove_host_gmtime_r(value,result);
}

static inline char *mangrove_host_asctime_r(const struct tm *value,char *result)
{ return asctime_s(result,64,value)==0?result:NULL; }

static inline char *mangrove_host_ctime_r(const time_t *value,char *result)
{ return ctime_s(result,64,value)==0?result:NULL; }

static inline size_t mangrove_host_strftime(char *buffer,size_t capacity,
                                             const char *format,
                                             const struct tm *value)
{
    size_t (*host_formatter)(char *,size_t,const char *,const struct tm *)=strftime;
    return host_formatter(buffer,capacity,format,value);
}

static inline int mangrove_host_setenv(const char *name,const char *value,
                                        int overwrite)
{
    if(!overwrite && getenv(name))return 0;
    return _putenv_s(name,value)==0?0:-1;
}

#define gmtime_r mangrove_host_gmtime_r
#define localtime_r mangrove_host_localtime_r
#define asctime_r mangrove_host_asctime_r
#define ctime_r mangrove_host_ctime_r
#define strftime mangrove_host_strftime
#define setenv mangrove_host_setenv
#define tzset _tzset
#ifndef TIME_UTC
#define TIME_UTC 1
#endif
#endif
