/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <mg/time.h>
#include "syscall.h"

mg_result_t mg_clock_monotonic(mg_monotonic_time_t *out)
{
    if (!out)
        return MG_ERR_BAD_ARGUMENT;
    return (mg_result_t)mg_syscall(61, (uintptr_t)out, 0, 0);
}

mg_result_t mg_clock_monotonic_info(mg_monotonic_info_t *out)
{
    if (!out)
        return MG_ERR_BAD_ARGUMENT;
    return (mg_result_t)mg_syscall(104, (uintptr_t)out, 0, 0);
}

mg_result_t mg_clock_realtime(mg_mangrove_time_t *out)
{
    if (!out)
        return MG_ERR_BAD_ARGUMENT;
    return (mg_result_t)mg_syscall(62, (uintptr_t)out, 0, 0);
}

mg_result_t mg_clock_realtime_info(mg_realtime_info_t *out)
{
    if (!out)
        return MG_ERR_BAD_ARGUMENT;
    return (mg_result_t)mg_syscall(102, (uintptr_t)out, 0, 0);
}

mg_result_t mg_clock_process_cpu(mg_process_cpu_time_t *out)
{
    if (!out)
        return MG_ERR_BAD_ARGUMENT;
    return (mg_result_t)mg_syscall(94, (uintptr_t)out, 0, 0);
}

u64 mg_clock_boot_id(void)
{
    return (u64)mg_syscall(63, 0, 0, 0);
}
