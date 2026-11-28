/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stddef.h>

#ifdef _WIN32
#include <malloc.h>

static inline void *host_aligned_alloc(size_t alignment, size_t size)
{
    return _aligned_malloc(size, alignment);
}

static inline void host_aligned_free(void *allocation)
{
    _aligned_free(allocation);
}
#else
#include <stdlib.h>

static inline void *host_aligned_alloc(size_t alignment, size_t size)
{
    return aligned_alloc(alignment, size);
}

static inline void host_aligned_free(void *allocation)
{
    free(allocation);
}
#endif
