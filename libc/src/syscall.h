/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdint.h>

/* Mangrove's x86-64 syscall registers carry pointer-width values. Express
 * that width directly so host fixtures do not inherit Windows LLP64 long. */
intptr_t mg_syscall(uintptr_t number, uintptr_t arg0,
                    uintptr_t arg1, uintptr_t arg2);
