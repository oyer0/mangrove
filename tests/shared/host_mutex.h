/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#ifdef _WIN32
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0600
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <errno.h>
#include <windows.h>

typedef SRWLOCK host_mutex_t;
#define HOST_MUTEX_INITIALIZER SRWLOCK_INIT

static inline int host_mutex_lock(host_mutex_t *mutex)
{
    AcquireSRWLockExclusive(mutex);
    return 0;
}

static inline int host_mutex_trylock(host_mutex_t *mutex)
{
    return TryAcquireSRWLockExclusive(mutex) ? 0 : EBUSY;
}

static inline int host_mutex_init(host_mutex_t *mutex)
{
    InitializeSRWLock(mutex);
    return 0;
}

static inline int host_mutex_destroy(host_mutex_t *mutex)
{
    (void)mutex;
    return 0;
}

static inline int host_mutex_unlock(host_mutex_t *mutex)
{
    ReleaseSRWLockExclusive(mutex);
    return 0;
}
#else
#include <errno.h>
#include <pthread.h>

typedef pthread_mutex_t host_mutex_t;
#define HOST_MUTEX_INITIALIZER PTHREAD_MUTEX_INITIALIZER

static inline int host_mutex_lock(host_mutex_t *mutex)
{
    return pthread_mutex_lock(mutex);
}

static inline int host_mutex_trylock(host_mutex_t *mutex)
{
    return pthread_mutex_trylock(mutex);
}

static inline int host_mutex_init(host_mutex_t *mutex)
{
    return pthread_mutex_init(mutex, NULL);
}

static inline int host_mutex_destroy(host_mutex_t *mutex)
{
    return pthread_mutex_destroy(mutex);
}

static inline int host_mutex_unlock(host_mutex_t *mutex)
{
    return pthread_mutex_unlock(mutex);
}
#endif
