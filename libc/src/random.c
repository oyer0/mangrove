/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <mg/random.h>
#include "syscall.h"

mg_result_t mg_random_status(void)
{
    return (mg_result_t)mg_syscall(100, 0, 0, 0);
}

mg_result_t mg_random_bytes(void *buffer, usize length)
{
    return (mg_result_t)mg_syscall(101, (uintptr_t)buffer,
                                   (uintptr_t)length, 0);
}
