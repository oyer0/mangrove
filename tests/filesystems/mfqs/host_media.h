/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    intptr_t handle;
} mfqs_media_file_t;

/* Open only a bounded, ordinary image file and perform exact offset I/O. */
bool mfqs_media_file_open(mfqs_media_file_t *file, const char *path,
                          uint64_t *size);
void mfqs_media_file_close(mfqs_media_file_t *file);
bool mfqs_media_file_flush(mfqs_media_file_t *file);
bool mfqs_media_file_read(mfqs_media_file_t *file, void *buffer, size_t size,
                          uint64_t offset);
bool mfqs_media_file_write(mfqs_media_file_t *file, const void *buffer,
                           size_t size, uint64_t offset);
