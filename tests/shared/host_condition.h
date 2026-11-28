/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "host_mutex.h"

#ifdef _WIN32
typedef CONDITION_VARIABLE host_condition_t;
#define HOST_CONDITION_INITIALIZER CONDITION_VARIABLE_INIT

static inline int host_condition_init(host_condition_t *condition)
{
    InitializeConditionVariable(condition);
    return 0;
}

static inline int host_condition_wait(host_condition_t *condition,
                                      host_mutex_t *mutex)
{
    return SleepConditionVariableSRW(condition, mutex, INFINITE, 0) ? 0 :
           (int)GetLastError();
}

static inline int host_condition_signal(host_condition_t *condition)
{
    WakeConditionVariable(condition);
    return 0;
}

static inline int host_condition_broadcast(host_condition_t *condition)
{
    WakeAllConditionVariable(condition);
    return 0;
}

static inline int host_condition_destroy(host_condition_t *condition)
{
    (void)condition;
    return 0;
}
#else
#include <pthread.h>

typedef pthread_cond_t host_condition_t;
#define HOST_CONDITION_INITIALIZER PTHREAD_COND_INITIALIZER

static inline int host_condition_init(host_condition_t *condition)
{
    return pthread_cond_init(condition, NULL);
}

static inline int host_condition_wait(host_condition_t *condition,
                                      host_mutex_t *mutex)
{
    return pthread_cond_wait(condition, mutex);
}

static inline int host_condition_signal(host_condition_t *condition)
{
    return pthread_cond_signal(condition);
}

static inline int host_condition_broadcast(host_condition_t *condition)
{
    return pthread_cond_broadcast(condition);
}

static inline int host_condition_destroy(host_condition_t *condition)
{
    return pthread_cond_destroy(condition);
}
#endif
