/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#ifdef _WIN32
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0600
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <errno.h>
#include <stdint.h>
#include <windows.h>
/* Mangrove's scheduler uses this enum identifier. Do not leak the unrelated
 * Win32 scheduling-priority macro into kernel fixture translation units. */
#ifdef THREAD_PRIORITY_NORMAL
#undef THREAD_PRIORITY_NORMAL
#endif

/* Kernel tests may shadow the CRT's process.h, and MinGW hides its thread
 * declarations under POSIX feature macros. Match the imported CRT ABI here so
 * host workers receive normal CRT per-thread initialization. */
typedef unsigned (__stdcall *host_beginthreadex_proc_t)(void *);
__declspec(dllimport) uintptr_t __cdecl _beginthreadex(
    void *security, unsigned stack_size, host_beginthreadex_proc_t entry,
    void *argument, unsigned flags, unsigned *thread_id);

typedef struct {
    uintptr_t handle;
    void *(*entry)(void *);
    void *argument;
} host_thread_t;

static unsigned __stdcall host_thread_start(void *opaque)
{
    host_thread_t *thread = (host_thread_t *)opaque;
    (void)thread->entry(thread->argument);
    return 0;
}

static inline int host_thread_create(host_thread_t *thread,
                                     void *(*entry)(void *), void *argument)
{
    thread->entry = entry;
    thread->argument = argument;
    thread->handle = _beginthreadex(NULL, 0, host_thread_start, thread, 0, NULL);
    return thread->handle ? 0 : (errno ? errno : -1);
}

static inline int host_thread_join(host_thread_t *thread)
{
    HANDLE handle = (HANDLE)thread->handle;
    DWORD status = WaitForSingleObject(handle, INFINITE);
    DWORD error = status == WAIT_OBJECT_0 ? ERROR_SUCCESS : GetLastError();
    if (!CloseHandle(handle) && error == ERROR_SUCCESS)
        error = GetLastError();
    thread->handle = 0;
    return (int)error;
}

static inline void host_thread_yield(void)
{
    if (!SwitchToThread())
        Sleep(0);
}
#else
#include <pthread.h>
#include <sched.h>

typedef pthread_t host_thread_t;

static inline int host_thread_create(host_thread_t *thread,
                                     void *(*entry)(void *), void *argument)
{
    return pthread_create(thread, NULL, entry, argument);
}

static inline int host_thread_join(host_thread_t *thread)
{
    return pthread_join(*thread, NULL);
}

static inline void host_thread_yield(void)
{
    (void)sched_yield();
}
#endif
