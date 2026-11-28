/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdlib.h>
#include <storage/format_internal.h>
#include <vfs.h>

/* Sanitized PE links can retain filesystem dispatch tables that an isolated
 * mounted-filesystem test never calls. Fail immediately if the test enters
 * the storage management paths; their real implementations run separately. */
#ifndef FS_TEST_REAL_MANAGEMENT
bool block_device_snapshot(const block_device_t *device, block_device_t *out)
{ (void)device; (void)out; abort(); }
int storage_management_range_preflight(block_device_t *device, u64 id,
                                       u64 lba, u64 count)
{ (void)device; (void)id; (void)lba; (void)count; abort(); }
bool storage_mutation_begin(void) { abort(); }
void storage_mutation_end(void) { abort(); }
int vfs_recovery_private_begin(block_device_t *device, u64 id,
                               const vfs_super_ops_t *ops,
                               vfs_recovery_handoff_t handoff, void *context,
                               vfs_super_t **out_super, u64 *out_id)
{
    (void)device; (void)id; (void)ops; (void)handoff; (void)context;
    (void)out_super; (void)out_id;
    abort();
}
void vfs_recovery_private_release(vfs_super_t *super) { (void)super; abort(); }
#endif

#ifndef FS_TEST_REAL_OPERATION_LOCK
bool mutex_lock(mutex_t *mutex) { (void)mutex; abort(); }
bool mutex_unlock(mutex_t *mutex) { (void)mutex; abort(); }
#endif

#ifdef FS_TEST_EXFAT_FORMATTER
int storage_format_execute_for_id(block_device_t *device, u64 id,
                                  const char *filesystem,
                                  storage_format_writer_t writer)
{ (void)device; (void)id; (void)filesystem; (void)writer; abort(); }
const block_device_t *storage_format_target(const storage_format_context_t *ctx)
{ (void)ctx; abort(); }
bool storage_format_read(storage_format_context_t *ctx, u64 lba,
                         u32 count, void *buffer)
{ (void)ctx; (void)lba; (void)count; (void)buffer; abort(); }
bool storage_format_write(storage_format_context_t *ctx, u64 lba,
                          u32 count, const void *buffer)
{ (void)ctx; (void)lba; (void)count; (void)buffer; abort(); }
#endif
