#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise production launch-path functions with host memory/filesystem stubs."""
from pathlib import Path
import os
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/shared"))
from host_fixture import HostFixture
CC = sys.argv[1] if len(sys.argv) > 1 else 'cc'
THREAD_FLAGS = [] if os.name == 'nt' else ['-pthread']


def function(path, name):
    source = (ROOT / path).read_text()
    match = re.search(r'^(?:static )?[A-Za-z_][^\n;{}]*\b' + name + r'\s*\(', source, re.M)
    assert match, name
    brace = source.index('{', match.end())
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end] + '\n'


def function_definition(path, name):
    source = (ROOT / path).read_text()
    pattern = re.compile(r'^(?:static )?[A-Za-z_][^\n;{}]*\b' +
                         re.escape(name) + r'\s*\(', re.M)
    for match in pattern.finditer(source):
        open_paren = source.index('(', match.start())
        depth = 1
        end_args = open_paren + 1
        while depth:
            depth += (source[end_args] == '(') - (source[end_args] == ')')
            end_args += 1
        brace = end_args
        while source[brace].isspace():
            brace += 1
        if source[brace] != '{':
            continue
        end, depth = brace + 1, 1
        while depth:
            depth += (source[end] == '{') - (source[end] == '}')
            end += 1
        return source[match.start():end] + '\n'
    raise AssertionError(name)


COMMON = r'''
#define _GNU_SOURCE
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#ifdef _WIN32
#include <malloc.h>
#endif
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include "host_barrier.h"
#include "host_mutex.h"
#include "host_thread.h"
typedef unsigned long long u64; typedef unsigned int u32; typedef unsigned char u8;
typedef long long i64; typedef size_t usize; typedef long isize;
#define MG_FILE_LINES_MAX 4096U
#define MG_FILE_LINE_CAPACITY 512U
#define MG_FILE_LINES_RESET 1U
#define VFS_OK 0
#define VFS_ERR_INVALID_PARAM -1
#define VFS_ERR_IO -3
#define VFS_ERR_NO_MEM -4
#define VFS_ERR_ACCESS_DENIED -8
#define VFS_ERR_DEVICE_GONE -11
#define VFS_ERR_UNSUPPORTED -6
#define VFS_OPEN_RDWR 3U
static inline void *host_page_alloc(size_t size) {
#ifdef _WIN32
    return _aligned_malloc(size, 4096U);
#else
    return aligned_alloc(4096U, size);
#endif
}
static inline void host_page_free(void *allocation) {
#ifdef _WIN32
    _aligned_free(allocation);
#else
    free(allocation);
#endif
}
'''


def run(name, source):
    with HostFixture("vmm-" + name) as workspace:
        directory = workspace.path
        path = Path(directory) / (name + '.c')
        binary = path.with_suffix('')
        path.write_text(COMMON + '#include "' + str(ROOT / "tests/kernel/process_cleanup_fixture.h") + '"\n' + source)
        workspace.run([CC, '-std=c11', '-Wall', '-Wextra', '-Werror', *THREAD_FLAGS,
                        '-fsanitize=address,undefined',
                        '-I' + str(ROOT / "tests/shared"),
                        str(path), '-o', str(binary)], check=True)
        workspace.run([str(binary)], check=True)


vmm = r'''
#define VMM_PAGE_SIZE 4096ULL
#define VMM_USER_ADDRESS_LIMIT 0x800000000000ULL
#define VMM_CPU_MASK_WORDS 1
#define PTE_USER 4ULL
#define PTE_READWRITE 2ULL
#define PTE_PRESENT 1ULL
#define PTE_HUGE 128ULL
#define PTE_NX (1ULL << 63)
#define PTE_FRAME_MASK 0x000ffffffffff000ULL
#define PMM_OWNED_FRAME_CAPACITY 1024U
typedef u64 phys_addr_t;
typedef struct {u64 entries[512];} page_table_t;
typedef struct {phys_addr_t physical;u64 generation;u32 slot;} pmm_owned_frame_t;
typedef host_mutex_t mutex_t;
typedef host_mutex_t spinlock_t;
typedef struct {mutex_t *waiting_mutex;} kernel_thread_t;
static kernel_thread_t test_current_thread;
static kernel_thread_t *thread_current(void){return &test_current_thread;}
typedef struct vmm_owned_frame {phys_addr_t physical;u32 user_pin_count;bool user_revoking;struct vmm_owned_frame*next;} vmm_owned_frame_t;
typedef struct {page_table_t *root;vmm_owned_frame_t *tables,*leaves;mutex_t operation_lock;u64 active_user_leases;bool destroy_pending,shootdown_pending;} vmm_address_space_metadata_t;
typedef struct {page_table_t *address_space;uintptr_t first_page;usize page_count;bool active;} vmm_user_range_lease_t;
typedef enum {VMM_USER_RANGE_REVOKE_INVALID=0,
 VMM_USER_RANGE_REVOKE_RETRY,VMM_USER_RANGE_REVOKED}
 vmm_user_range_revoke_result_t;
static page_table_t *kernel_pml4,*active_pml4;static spinlock_t vmm_metadata_lock=HOST_MUTEX_INITIALIZER,vmm_kernel_lock=HOST_MUTEX_INITIALIZER;
static phys_addr_t framebuffer_first,framebuffer_limit;
static phys_addr_t owned_frame_physical;
static vmm_address_space_metadata_t meta;
static mutex_t *refused_mutex;
static unsigned mutex_lock_calls;
static unsigned table_allocations,table_frees;static int fail_after=-1;
static bool mutex_lock(mutex_t*m){mutex_lock_calls++;if(m==refused_mutex)return false;return host_mutex_lock(m)==0;}
static void mutex_unlock(mutex_t*m){assert(host_mutex_unlock(m)==0);}
static void assert_mutex_unlocked(mutex_t*m){assert(host_mutex_trylock(m)==0);assert(host_mutex_unlock(m)==0);}
static u64 spin_lock_irqsave(spinlock_t*l){assert(host_mutex_lock(l)==0);return 0;}
static void spin_unlock_irqrestore(spinlock_t*l,u64 flags){(void)flags;assert(host_mutex_unlock(l)==0);}
static bool phys_map_contains(u64 p){return p!=0;}
static bool pmm_owned_frame_mapping_begin_physical(phys_addr_t physical,
                                                    bool leased) {
    return leased || physical != owned_frame_physical;
}
static page_table_t *vmm_alloc_table(void){if(fail_after==0)return NULL;if(fail_after>0)fail_after--;table_allocations++;page_table_t*p=host_page_alloc(4096);assert(p);memset(p,0,4096);return p;}
static void pmm_free_frame(u64 p){table_frees++;host_page_free((void*)(uintptr_t)p);}
static phys_addr_t vmm_table_phys(page_table_t*t){return (u64)(uintptr_t)t;}
static page_table_t *vmm_table_from_phys(u64 p){return (page_table_t*)(uintptr_t)(p&PTE_FRAME_MASK);}
static void *kmalloc(usize n){return malloc(n);}
static void kfree(void*p){free(p);}
static vmm_address_space_metadata_t*vmm_metadata_find(const page_table_t*p){return p==meta.root?&meta:NULL;}
static bool vmm_owned_contains(const vmm_owned_frame_t*n,u64 p){for(;n;n=n->next)if(n->physical==p)return true;return false;}
static vmm_owned_frame_t*vmm_owned_find(vmm_owned_frame_t*n,u64 p){for(;n;n=n->next)if(n->physical==p)return n;return NULL;}
static vmm_owned_frame_t*vmm_owned_detach(vmm_owned_frame_t**list,u64 p){while(*list){if((*list)->physical==p){vmm_owned_frame_t*n=*list;*list=n->next;n->next=NULL;return n;}list=&(*list)->next;}return NULL;}
static void vmm_owned_insert(vmm_owned_frame_t**list,vmm_owned_frame_t*n,u64 p){n->physical=p;n->user_pin_count=0;n->user_revoking=false;n->next=*list;*list=n;}
static bool vmm_address_space_validate_locked(page_table_t*p){return p==meta.root;}
static void vmm_capture_active_targets_locked(vmm_address_space_metadata_t*m,u64*out){(void)m;out[0]=0;}
static void vmm_tlb_shootdown(u64*targets,page_table_t*p){(void)targets;(void)p;}
static void vmm_reload_current_cr3(void){}
static void panic(const char*s){fprintf(stderr,"%s\n",s);abort();}
static void invalidate_page(void *p){(void)p;}
'''
for name in ['vmm_framebuffer_page','vmm_user_child_reserved','vmm_user_path_available',
             'vmm_map_user_page','vmm_user_range_leaf_locked',
             'vmm_user_range_accessible','vmm_user_range_valid',
             'vmm_user_range_writable','vmm_user_subrange_unmapped_locked',
             'vmm_user_range_unmapped',
             'vmm_user_page_executable_locked','vmm_user_range_executable',
             'vmm_user_range_lease',
             'vmm_user_range_release','vmm_user_range_revoke',
             'vmm_unmap_user_page',
             'vmm_unmap_user_range']:
    code = function('kernel/src/vmm.c', name)
    code = re.sub(r'__asm__ volatile\("invlpg.*?;', 'invalidate_page(virtual_addr);', code, flags=re.S)
    vmm += code
vmm += r'''
typedef struct {host_barrier_t held,release;vmm_user_range_lease_t lease;bool acquired;} lease_race_t;
static void *lease_worker(void *opaque){lease_race_t*r=opaque;r->acquired=vmm_user_range_lease(meta.root,(void*)0x800000,8192,true,&r->lease);int x=host_barrier_wait(&r->held);assert(x==0||x==HOST_BARRIER_SERIAL_THREAD);x=host_barrier_wait(&r->release);assert(x==0||x==HOST_BARRIER_SERIAL_THREAD);if(r->acquired)vmm_user_range_release(&r->lease);return NULL;}
static u64 map(u64 address){u64 frame=(u64)(uintptr_t)host_page_alloc(4096);assert(frame);assert(vmm_map_user_page(meta.root,(void*)(uintptr_t)address,frame,PTE_USER|PTE_READWRITE));assert_mutex_unlocked(&meta.operation_lock);return frame;}
int main(void){
 kernel_pml4=host_page_alloc(4096);memset(kernel_pml4,0,4096);meta.root=host_page_alloc(4096);memset(meta.root,0,4096);
 assert(host_mutex_init(&meta.operation_lock)==0);
 active_pml4=meta.root;
 framebuffer_first=0x80000000ULL;framebuffer_limit=framebuffer_first+4096;
 assert(!vmm_map_user_page(meta.root,(void*)0x700000,framebuffer_first,PTE_USER));
 assert(table_allocations==0);framebuffer_limit=0;
 owned_frame_physical=(u64)(uintptr_t)host_page_alloc(4096);assert(owned_frame_physical);
 assert(!vmm_map_user_page(meta.root,(void*)0x700000,owned_frame_physical,PTE_USER));
 assert(table_allocations==0&&!meta.leaves);host_page_free((void*)(uintptr_t)owned_frame_physical);owned_frame_physical=0;
 u64 first=map(0x400000);assert(table_allocations==3&&table_frees==0);map(0x401000);assert(table_allocations==3);map(0x600000);assert(table_allocations==4);map(0x40000000);assert(table_allocations==6);map(1ULL<<39);assert(table_allocations==9);
 assert(vmm_user_range_writable((void*)0x400000,4096));
 assert(vmm_user_range_executable(meta.root,0x400000,4096));
 assert(!vmm_user_range_unmapped(meta.root,0x400000,4096));
 assert(vmm_user_range_unmapped(meta.root,0x404000,4096));
 assert(!vmm_user_range_unmapped(meta.root,0x404000,8192-1));
 assert(!vmm_user_range_writable((void*)(uintptr_t)(0x100000000000000ULL+0x400000ULL),4));
 assert(!vmm_user_range_writable((void*)(uintptr_t)(VMM_USER_ADDRESS_LIMIT-2),4));
 assert(!vmm_user_range_writable((void*)0x400000,8192+1));
 u64 read_only=(u64)(uintptr_t)host_page_alloc(4096);assert(read_only);
 assert(vmm_map_user_page(meta.root,(void*)0x402000,read_only,PTE_USER));
 assert(vmm_user_range_valid((void*)0x402000,4));
 assert(!vmm_user_range_writable((void*)0x402000,4));
 u64 nx=(u64)(uintptr_t)host_page_alloc(4096);assert(nx);
 assert(vmm_map_user_page(meta.root,(void*)0x403000,nx,PTE_USER|PTE_NX));
 assert(!vmm_user_range_executable(meta.root,0x403000,1));
 assert(!vmm_user_range_executable(meta.root,VMM_USER_ADDRESS_LIMIT-1,2));
 assert(!vmm_user_range_writable((void*)0x401fff,2));
 assert(vmm_user_range_writable((void*)0x401fff,1));
 /* A syscall lease prevents unmap until the final kernel access is done. The
    barriers hold the lease in another host thread while production unmap is
    attempted, rather than relying on a timing race. */
 u64 leased_first=map(0x800000),leased_second=map(0x801000);
 unsigned range_frame_frees=table_frees;
 lease_race_t race={0};
 assert(host_barrier_init(&race.held,NULL,2)==0);
 assert(host_barrier_init(&race.release,NULL,2)==0);
 host_thread_t lease_thread;assert(host_thread_create(&lease_thread,lease_worker,&race)==0);
 int sync_result=host_barrier_wait(&race.held);assert(sync_result==0||sync_result==HOST_BARRIER_SERIAL_THREAD);
 assert(race.acquired&&race.lease.page_count==2&&meta.active_user_leases==2);
 assert(!vmm_unmap_user_page(meta.root,(void*)0x800000,&leased_first));
 assert(!vmm_unmap_user_range(meta.root,(void*)0x800000,2));
 assert((meta.active_user_leases==2)&&vmm_user_range_writable((void*)0x800000,8192));
 mutex_t unrelated_handoff_mutex;
 refused_mutex=&meta.operation_lock;
 test_current_thread.waiting_mutex=&unrelated_handoff_mutex;
 unsigned lock_calls_before_revoke=mutex_lock_calls;
 assert(vmm_user_range_revoke(meta.root,(void*)0x800000,2)==
        VMM_USER_RANGE_REVOKE_RETRY);
 assert(mutex_lock_calls==lock_calls_before_revoke);
 assert(!vmm_user_range_leaf_locked(&meta,meta.root,0x800000,false)->user_revoking);
 test_current_thread.waiting_mutex=&meta.operation_lock;
 assert(vmm_user_range_revoke(meta.root,(void*)0x800000,2)==
        VMM_USER_RANGE_REVOKE_RETRY);
 assert(mutex_lock_calls==lock_calls_before_revoke);
 test_current_thread.waiting_mutex=NULL;
 refused_mutex=&meta.operation_lock;
 assert(vmm_user_range_revoke(meta.root,(void*)0x800000,2)==
        VMM_USER_RANGE_REVOKE_RETRY);
 assert(mutex_lock_calls==lock_calls_before_revoke+1U);
 assert(!vmm_user_range_leaf_locked(&meta,meta.root,0x800000,false)->user_revoking);
 refused_mutex=NULL;
 assert(vmm_user_range_revoke(meta.root,(void*)0x800000,2)==
        VMM_USER_RANGE_REVOKED);
 assert(!vmm_user_range_lease(meta.root,(void*)0x800000,4,true,
                              &(vmm_user_range_lease_t){0}));
 assert(!vmm_user_range_valid((void*)0x800000,1));
 assert(!vmm_unmap_user_range(meta.root,(void*)0x800000,2));
 sync_result=host_barrier_wait(&race.release);assert(sync_result==0||sync_result==HOST_BARRIER_SERIAL_THREAD);
 assert(host_thread_join(&lease_thread)==0&&meta.active_user_leases==0);
 assert(process_cleanup_fixture_work & PROCESS_CLEANUP_WORKER_REAP);
 assert(host_barrier_destroy(&race.held)==0&&host_barrier_destroy(&race.release)==0);
 assert(vmm_unmap_user_range(meta.root,(void*)0x800000,2));
 assert(table_frees==range_frame_frees+2U);
 (void)leased_second;
 assert(!vmm_user_range_valid((void*)0x800000,1));
 assert(vmm_user_range_revoke(meta.root,(void*)0x800000,1)==
        VMM_USER_RANGE_REVOKE_INVALID);
 u64 intact_first=map(0x800000),intact_second=map(0x801000);
 u64 intact_third=map(0x802000);
 assert(!vmm_unmap_user_range(meta.root,(void*)0x800000,4));
 assert(vmm_user_range_valid((void*)0x800000,3*4096));
 assert(vmm_unmap_user_range(meta.root,(void*)0x800000,3));
 assert(table_frees==range_frame_frees+5U);
 (void)intact_first;(void)intact_second;(void)intact_third;
 assert(!vmm_map_user_page(meta.root,(void*)0x400000,first,PTE_USER));assert(table_allocations==10);assert_mutex_unlocked(&meta.operation_lock);
 assert(!vmm_map_user_page(meta.root,(void*)0x402000,first,PTE_USER));assert_mutex_unlocked(&meta.operation_lock);
 fail_after=1;u64 frame=(u64)(uintptr_t)host_page_alloc(4096);assert(!vmm_map_user_page(meta.root,(void*)(2ULL<<39),frame,PTE_USER));assert(table_allocations==11&&table_frees==range_frame_frees+6U);assert_mutex_unlocked(&meta.operation_lock);host_page_free((void*)(uintptr_t)frame);fail_after=-1;
 meta.root->entries[3]=vmm_table_phys(kernel_pml4)|PTE_PRESENT;frame=(u64)(uintptr_t)host_page_alloc(4096);assert(!vmm_map_user_page(meta.root,(void*)(3ULL<<39),frame,PTE_USER));host_page_free((void*)(uintptr_t)frame);assert(table_allocations==11);
 for(unsigned i=0;i<512;i++)assert(kernel_pml4->entries[i]==0);
 while(meta.leaves){vmm_owned_frame_t*n=meta.leaves;meta.leaves=n->next;host_page_free((void*)(uintptr_t)n->physical);free(n);}
 while(meta.tables){vmm_owned_frame_t*n=meta.tables;meta.tables=n->next;host_page_free((void*)(uintptr_t)n->physical);free(n);}host_page_free(meta.root);host_page_free(kernel_pml4);
 puts("page tables: allocations 3/0/1/2/3, duplicate/unowned rejection, failure cleanup, kernel isolation passed");
}
'''


run('vmm', vmm)


kernel_map = r'''
#define VMM_USER_ADDRESS_LIMIT 0x0000800000000000ULL
#define VMM_DIRECT_MAP_PML4_FIRST ((0xffff800000000000ULL >> 39) & 0x1ffU)
#define VMM_DIRECT_MAP_PML4_LAST (((0xffff800000000000ULL + 0x0000400000000000ULL - 1U) >> 39) & 0x1ffU)
#define VMM_HEAP_PML4_INDEX ((0xffffc00000000000ULL >> 39) & 0x1ffU)
#define VMM_IOREMAP_PML4_INDEX ((0xffffc08000000000ULL >> 39) & 0x1ffU)
#define KERNEL_VMM_RANGE_BASE 0xffffc10000000000ULL
#define KERNEL_VMM_RANGE_LIMIT 0xffffc18000000000ULL
#define KERNEL_HEAP_BASE 0xffffc00000000000ULL
#define KERNEL_HEAP_LIMIT 0xffffc08000000000ULL
#define VMM_PAGE_SIZE 4096ULL
#define VMM_KERNEL_RANGE_PML4_INDEX ((KERNEL_VMM_RANGE_BASE >> 39) & 0x1ffU)
#define VMM_IMAGE_PML4_INDEX ((0xffffffff80000000ULL >> 39) & 0x1ffU)
#define PTE_PRESENT 1ULL
#define PTE_READWRITE 2ULL
#define PTE_USER 4ULL
#define PTE_HUGE 128ULL
#define PTE_FRAME_MASK 0x000ffffffffff000ULL
#define PTE_NX (1ULL << 63)
#define PTE_PAT_4K 128ULL
#define PTE_CACHEDISABLE 16ULL
#define PTE_WRITETHROUGH 8ULL
typedef u64 phys_addr_t;
typedef u64 virt_addr_t;
static phys_addr_t framebuffer_first,framebuffer_limit;
static virt_addr_t framebuffer_virtual;
static u64 framebuffer_cache_flags;
typedef struct { u64 entries[512]; } page_table_t;
typedef struct {phys_addr_t physical;u64 generation;u32 slot;} pmm_owned_frame_t;
typedef struct {virt_addr_t base;u64 page_count;u64 generation;} vmm_kernel_range_t;
typedef struct {
    u64 base, page_count, mapped_pages, generation;
    u64 unmap_first_page, unmap_page_count;
    u32 state;
} vmm_kernel_range_record_t;
#define VMM_KERNEL_RANGE_ACTIVE 1U
typedef int spinlock_t;
static spinlock_t vmm_kernel_range_lock;
static vmm_kernel_range_record_t vmm_kernel_ranges[1];
static u64 spin_lock_irqsave(spinlock_t *lock) { assert(!*lock); *lock=1; return 0; }
static void spin_unlock_irqrestore(spinlock_t *lock,u64 flags) { (void)flags; assert(*lock); *lock=0; }
static bool vmm_kernel_range_record_valid(const vmm_kernel_range_record_t *r) {
    return r && r->generation && r->state == VMM_KERNEL_RANGE_ACTIVE;
}
static page_table_t *kernel_pml4, *active_pml4;
static unsigned table_attempts, table_allocations, table_frees;
static int fail_after = -1;
static page_table_t *allocated_tables[32];
static bool table_live[32];
static unsigned table_slots;
static bool range_map_allowed;
static unsigned range_mapping_commits;
static bool owned_frame_valid, owned_frame_mapped;
static bool pmm_owned_frame_mapping_begin(const pmm_owned_frame_t *frame) {
    if (!frame || !owned_frame_valid || owned_frame_mapped ||
        frame->physical != 0x62345000U || frame->generation != 7U ||
        frame->slot != 2U) return false;
    owned_frame_mapped = true;
    return true;
}
static bool pmm_owned_frame_mapping_begin_physical(phys_addr_t physical,
                                                   bool leased) {
    if (physical == 0x62345000U) {
        if (!leased || !pmm_owned_frame_mapping_begin(
                &(pmm_owned_frame_t){physical, 7U, 2U}))
            return false;
    }
    return true;
}
static bool phys_map_contains(u64 physical) { return physical != 0; }
static phys_addr_t vmm_table_phys(const page_table_t *table) {
    return (phys_addr_t)(uintptr_t)table;
}
static page_table_t *vmm_table_from_phys(phys_addr_t physical) {
    return (page_table_t *)(uintptr_t)(physical & PTE_FRAME_MASK);
}
static page_table_t *vmm_alloc_table(void) {
    table_attempts++;
    if (fail_after == 0) return NULL;
    if (fail_after > 0) fail_after--;
    page_table_t *table = host_page_alloc(4096U);
    assert(table && table_slots < 32U);
    memset(table, 0, 4096U);
    allocated_tables[table_slots] = table;
    table_live[table_slots++] = true;
    table_allocations++;
    return table;
}
static void pmm_free_frame(phys_addr_t physical) {
    page_table_t *table = (page_table_t *)(uintptr_t)physical;
    for (unsigned i = 0; i < table_slots; i++) {
        if (allocated_tables[i] == table && table_live[i]) {
            table_live[i] = false;
            table_frees++;
            host_page_free(table);
            return;
        }
    }
    assert(!"VMM released a table frame it did not allocate");
}
static bool vmm_kernel_shared_pml4_index(u32 index) {
    return (index >= VMM_DIRECT_MAP_PML4_FIRST &&
            index <= VMM_DIRECT_MAP_PML4_LAST) ||
           index == VMM_HEAP_PML4_INDEX ||
           index == VMM_IOREMAP_PML4_INDEX ||
           index == VMM_KERNEL_RANGE_PML4_INDEX ||
           index == VMM_IMAGE_PML4_INDEX;
}
static bool vmm_kernel_range_authorizes_mapping_locked(u64 address,
                                                        u32 *record_index) {
    bool allowed = range_map_allowed &&
                   ((address >= KERNEL_VMM_RANGE_BASE &&
                     address < KERNEL_VMM_RANGE_LIMIT) ||
                    (address >= KERNEL_HEAP_BASE &&
                     address < KERNEL_HEAP_LIMIT)) &&
                   !(address & (VMM_PAGE_SIZE - 1U));
    if (allowed) *record_index = 0U;
    return allowed;
}
static void vmm_kernel_range_mapping_committed_locked(u32 record_index) {
    assert(record_index == 0U);
    range_mapping_commits++;
}
'''
kernel_map += function_definition('kernel/src/vmm.c', 'vmm_framebuffer_page')
kernel_map += function_definition('kernel/src/vmm.c',
                                  'vmm_kernel_range_bounds_valid')
kernel_map += function('kernel/src/vmm.c', 'vmm_map_kernel_one_internal')
kernel_map += r'''
static u64 base = 0xffffc00000000000ULL;
static void reset_root(void) {
    kernel_pml4 = host_page_alloc(4096U);
    assert(kernel_pml4);
    memset(kernel_pml4, 0, 4096U);
    active_pml4 = NULL;
    table_attempts = table_allocations = table_frees = table_slots = 0;
    memset(allocated_tables, 0, sizeof(allocated_tables));
    memset(table_live, 0, sizeof(table_live));
    fail_after = -1;
}
static void assert_root_slot_empty(u32 slot) {
    assert(kernel_pml4->entries[slot] == 0);
}
static void release_tables_and_root(void) {
    for (unsigned i = 0; i < table_slots; i++) {
        if (table_live[i]) pmm_free_frame(vmm_table_phys(allocated_tables[i]));
    }
    host_page_free(kernel_pml4);
    kernel_pml4 = NULL;
}
int main(void) {
    reset_root();
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)KERNEL_VMM_RANGE_BASE, 0x12345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(table_attempts == 0U &&
           kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] == 0U);
    fail_after = 0;
    assert(!vmm_map_kernel_one_internal(kernel_pml4, (void *)(uintptr_t)base,
                                        0x12345000U,
                                        PTE_PRESENT | PTE_READWRITE, false,
                                        NULL, NULL));
    assert(table_attempts == 1U && table_allocations == 0U &&
           table_frees == 0U);
    assert_root_slot_empty(VMM_HEAP_PML4_INDEX);
    release_tables_and_root();

    for (int successful_allocations = 1; successful_allocations <= 2;
         successful_allocations++) {
        reset_root();
        fail_after = successful_allocations;
        assert(!vmm_map_kernel_one_internal(kernel_pml4,
                    (void *)(uintptr_t)base, 0x12345000U,
                    PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
        assert(table_attempts == (unsigned)successful_allocations + 1U);
        assert(table_allocations == (unsigned)successful_allocations &&
               table_frees == table_allocations);
        assert_root_slot_empty(VMM_HEAP_PML4_INDEX);
        release_tables_and_root();
    }

    reset_root();
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)KERNEL_VMM_RANGE_BASE, 0x12345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(table_allocations == 0U);
    range_map_allowed = true;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)KERNEL_VMM_RANGE_BASE, 0x12345001U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)KERNEL_VMM_RANGE_BASE, 0x12345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(table_allocations == 3U &&
           kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] != 0U);
    assert(range_mapping_commits == 1U);
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)KERNEL_VMM_RANGE_BASE, 0x22345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(range_mapping_commits == 1U);
    release_tables_and_root();
    range_map_allowed = false;

    /* Owned frame mapping begins only after detached page tables are ready;
     * failed table allocation leaves the physical owner releasable. */
    reset_root();
    range_map_allowed = true;
    owned_frame_valid = true;
    owned_frame_mapped = false;
    vmm_kernel_range_t owned_range = {
        KERNEL_HEAP_BASE + 0x200000U, 2U, 17U
    };
    vmm_kernel_ranges[0] = (vmm_kernel_range_record_t){
        .base = owned_range.base,
        .page_count = owned_range.page_count,
        .generation = owned_range.generation,
        .state = VMM_KERNEL_RANGE_ACTIVE
    };
    fail_after = 1;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)owned_range.base, 0x62345000U,
                PTE_PRESENT | PTE_READWRITE, false,
                &(pmm_owned_frame_t){0x62345000U, 7U, 2U}, &owned_range));
    assert(!owned_frame_mapped && table_allocations == table_frees);
    fail_after = -1;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)owned_range.base, 0x62345000U,
                PTE_PRESENT | PTE_READWRITE, false,
                &(pmm_owned_frame_t){0x62345000U, 8U, 2U}, &owned_range));
    assert(!owned_frame_mapped && table_allocations == table_frees);
    assert(vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)owned_range.base, 0x62345000U,
                PTE_PRESENT | PTE_READWRITE, false,
                &(pmm_owned_frame_t){0x62345000U, 7U, 2U}, &owned_range));
    assert(owned_frame_mapped);
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)(owned_range.base + 4096U),
                0x62345000U, PTE_PRESENT | PTE_READWRITE, false,
                &(pmm_owned_frame_t){0x62345000U, 7U, 2U}, &owned_range));
    release_tables_and_root();
    vmm_kernel_ranges[0] = (vmm_kernel_range_record_t){0};
    owned_frame_valid = false;
    owned_frame_mapped = false;
    range_map_allowed = false;

    reset_root();
    assert(vmm_map_kernel_one_internal(kernel_pml4, (void *)(uintptr_t)base,
                                       0x12345000U,
                                       PTE_PRESENT | PTE_READWRITE, false,
                                       NULL, NULL));
    assert(table_allocations == 3U && table_frees == 0U);
    u32 root_index = VMM_HEAP_PML4_INDEX;
    page_table_t *pdpt = vmm_table_from_phys(kernel_pml4->entries[root_index]);
    page_table_t *pd = vmm_table_from_phys(pdpt->entries[(base >> 30) & 0x1ffU]);
    page_table_t *pt = vmm_table_from_phys(pd->entries[(base >> 21) & 0x1ffU]);
    assert(pt->entries[(base >> 12) & 0x1ffU] ==
           (0x12345000U | PTE_PRESENT | PTE_READWRITE));

    /* An allocation failure below an existing PDPT must leave that PDPT's
     * target entry unchanged and return every detached table frame. */
    u64 next_gib = base + (1ULL << 30);
    fail_after = 1;
    unsigned allocations_before = table_allocations;
    unsigned frees_before = table_frees;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)next_gib, 0x22345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(table_allocations == allocations_before + 1U &&
           table_frees == frees_before + 1U);
    assert(pdpt->entries[(next_gib >> 30) & 0x1ffU] == 0);

    /* Allocation at the leaf-table level is also failure-atomic. */
    u64 next_2m = base + (1ULL << 21);
    fail_after = 0;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)next_2m, 0x32345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(pd->entries[(next_2m >> 21) & 0x1ffU] == 0);

    /* A new PML4 subtree is built fully before its root entry is installed. */
    u64 next_pml4 = base + (1ULL << 39);
    fail_after = 2;
    allocations_before = table_allocations;
    frees_before = table_frees;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)next_pml4, 0x42345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(table_allocations == allocations_before + 2U &&
           table_frees == frees_before + 2U);
    assert_root_slot_empty(root_index + 1U);

    fail_after = -1;
    assert(vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)(base + 4096U), 0x52345000U,
                PTE_PRESENT | PTE_READWRITE, false, NULL, NULL));
    assert(table_allocations - table_frees == 3U);
    framebuffer_first = 0x61234000U;
    framebuffer_limit = framebuffer_first + 4096U;
    framebuffer_virtual = base + 8192U;
    framebuffer_cache_flags = PTE_PAT_4K;
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)(base + 12288U), framebuffer_first,
                PTE_READWRITE | PTE_PAT_4K, false, NULL, NULL));
    assert(!vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)framebuffer_virtual, framebuffer_first,
                PTE_READWRITE, false, NULL, NULL));
    assert(vmm_map_kernel_one_internal(kernel_pml4,
                (void *)(uintptr_t)framebuffer_virtual, framebuffer_first,
                PTE_READWRITE | PTE_PAT_4K, false, NULL, NULL));
    release_tables_and_root();
    puts("kernel mappings: detached page-table construction and allocation-failure ownership passed");
}
'''
run('vmm-kernel-map', kernel_map)


bootstrap_guard = r'''
typedef struct { bool bsp, online; } cpu_local_t;
static cpu_local_t cpu, extra_cpu;
static u32 online_cpus, discovered_cpus, map_calls;
static bool interrupts_enabled, map_result = true;
static cpu_local_t *cpu_current(void) { return &cpu; }
static u32 cpu_online_count(void) { return online_cpus; }
static u32 cpu_count(void) { return discovered_cpus; }
static cpu_local_t *cpu_by_index(u32 index) {
    if (index == 0U) return &cpu;
    if (index == 1U) return &extra_cpu;
    return NULL;
}
static bool vmm_interrupts_enabled(void) { return interrupts_enabled; }
typedef int page_table_t;
typedef u64 phys_addr_t;
static bool vmm_map(page_table_t *pml4, void *address, phys_addr_t physical,
                    u64 flags) {
    (void)pml4; (void)address; (void)physical; (void)flags;
    map_calls++;
    return map_result;
}
'''
bootstrap_guard += function('kernel/src/vmm.c', 'vmm_map_kernel_bootstrap')
bootstrap_guard += r'''
int main(void) {
    page_table_t root = 0;
    cpu = (cpu_local_t){.bsp = true, .online = true};
    online_cpus = 0; /* CPU topology has not yet been published. */
    interrupts_enabled = false;
    assert(vmm_map_kernel_bootstrap(&root, (void *)1, 4096, 3));
    assert(map_calls == 1U);
    interrupts_enabled = true;
    assert(!vmm_map_kernel_bootstrap(&root, (void *)1, 4096, 3));
    online_cpus = 2;
    interrupts_enabled = false;
    assert(!vmm_map_kernel_bootstrap(&root, (void *)1, 4096, 3));
    online_cpus = 1;
    discovered_cpus = 2;
    extra_cpu = (cpu_local_t){.bsp = false, .online = true};
    assert(!vmm_map_kernel_bootstrap(&root, (void *)1, 4096, 3));
    extra_cpu.online = false;
    discovered_cpus = 0;
    cpu.bsp = false;
    assert(!vmm_map_kernel_bootstrap(&root, (void *)1, 4096, 3));
    cpu.bsp = true; cpu.online = false;
    assert(!vmm_map_kernel_bootstrap(&root, (void *)1, 4096, 3));
    assert(map_calls == 1U);
    puts("kernel mapping bootstrap: IF, BSP identity, and online-CPU guards passed");
}
'''
run('vmm-bootstrap-guard', bootstrap_guard)


bootstrap_unmap = r'''
#define VMM_PAGE_SIZE 4096ULL
#define PTE_PRESENT 1ULL
#define PTE_READWRITE 2ULL
#define PTE_USER 4ULL
#define PTE_HUGE 128ULL
#define PTE_FRAME_MASK 0x000ffffffffff000ULL
typedef u64 phys_addr_t;
typedef struct { u64 entries[512]; } __attribute__((aligned(4096))) page_table_t;
static page_table_t *kernel_pml4;
static int vmm_kernel_lock;
static bool bootstrap_mapping_active;
static phys_addr_t released_frames[4];
static unsigned released_count, invalidations;
static uintptr_t invalidated_address;
static u64 spin_lock_irqsave(int *lock) {
    assert(!*lock); *lock = 1; return 0;
}
static void spin_unlock_irqrestore(int *lock, u64 flags) {
    (void)flags; assert(*lock); *lock = 0;
}
static page_table_t *vmm_table_from_phys(u64 physical) {
    return (page_table_t *)(uintptr_t)(physical & PTE_FRAME_MASK);
}
static void pmm_free_frame(phys_addr_t physical) {
    assert(released_count < sizeof(released_frames) / sizeof(released_frames[0]));
    released_frames[released_count++] = physical;
}
static void invalidate_page(void *address) {
    invalidations++;
    invalidated_address = (uintptr_t)address;
}
'''
bootstrap_unmap += function_definition('kernel/src/vmm.c', 'vmm_table_empty')
bootstrap_unmap_code = function_definition(
    'kernel/src/vmm.c', 'vmm_unmap_bootstrap_page')
bootstrap_unmap_code = re.sub(
    r'__asm__ volatile\("invlpg \(%0\)" :: "r"\(\(void \*\)\(uintptr_t\)vaddr\)\s*:\s*"memory"\);',
    'invalidate_page((void *)(uintptr_t)vaddr);', bootstrap_unmap_code)
assert 'invlpg' not in bootstrap_unmap_code
bootstrap_unmap += bootstrap_unmap_code
bootstrap_unmap += r'''
static u64 table_entry(page_table_t *table) {
    return ((u64)(uintptr_t)table & PTE_FRAME_MASK) |
           PTE_PRESENT | PTE_READWRITE;
}
static void reset_observations(void) {
    released_count = 0;
    invalidations = 0;
    invalidated_address = 0;
}
int main(void) {
    page_table_t *pdpt = host_page_alloc(VMM_PAGE_SIZE);
    page_table_t *pd = host_page_alloc(VMM_PAGE_SIZE);
    page_table_t *pt = host_page_alloc(VMM_PAGE_SIZE);
    const phys_addr_t trampoline = 0x9f000U;
    assert(pdpt && pd && pt);
    kernel_pml4 = host_page_alloc(VMM_PAGE_SIZE);
    assert(kernel_pml4);
    memset(kernel_pml4, 0, VMM_PAGE_SIZE);
    memset(pdpt, 0, VMM_PAGE_SIZE);
    memset(pd, 0, VMM_PAGE_SIZE);
    memset(pt, 0, VMM_PAGE_SIZE);
    kernel_pml4->entries[0] = table_entry(pdpt);
    pdpt->entries[0] = table_entry(pd);
    pd->entries[0] = table_entry(pt);
    pt->entries[trampoline / VMM_PAGE_SIZE] = trampoline |
        PTE_PRESENT | PTE_READWRITE;
    bootstrap_mapping_active = true;

    /* Teardown must return only the empty PT hierarchy, never the low-memory
     * trampoline leaf, which PMM intentionally reserves. */
    assert(vmm_unmap_bootstrap_page(trampoline));
    assert(released_count == 3U);
    assert(released_frames[0] == (u64)(uintptr_t)pdpt);
    assert(released_frames[1] == (u64)(uintptr_t)pd);
    assert(released_frames[2] == (u64)(uintptr_t)pt);
    for (unsigned i = 0; i < released_count; i++)
        assert(released_frames[i] != trampoline);
    assert(kernel_pml4->entries[0] == 0 && !bootstrap_mapping_active);
    assert(invalidations == 1U && invalidated_address == trampoline);

    /* A mismatched leaf is rejected without invalidating or releasing any
     * table or mapped frame. */
    memset(pdpt, 0, VMM_PAGE_SIZE);
    memset(pd, 0, VMM_PAGE_SIZE);
    memset(pt, 0, VMM_PAGE_SIZE);
    kernel_pml4->entries[0] = table_entry(pdpt);
    pdpt->entries[0] = table_entry(pd);
    pd->entries[0] = table_entry(pt);
    pt->entries[trampoline / VMM_PAGE_SIZE] = 0x8f000U | PTE_PRESENT;
    bootstrap_mapping_active = true;
    reset_observations();
    assert(!vmm_unmap_bootstrap_page(trampoline));
    assert(released_count == 0U && invalidations == 0U &&
           bootstrap_mapping_active && kernel_pml4->entries[0] != 0 &&
           (pt->entries[trampoline / VMM_PAGE_SIZE] & PTE_FRAME_MASK) ==
               0x8f000U);
    host_page_free(pt); host_page_free(pd); host_page_free(pdpt); host_page_free(kernel_pml4);
    puts("bootstrap unmap: reserved leaf preserved, empty table hierarchy reclaimed, mismatched leaf rejected");
}
'''
run('vmm-bootstrap-unmap', bootstrap_unmap)


kernel_range = r'''
#include "host_barrier.h"
#include "host_mutex.h"
#include "host_thread.h"
#include <stdatomic.h>
#include <setjmp.h>
#define VMM_PAGE_SIZE 4096ULL
#define VMM_KERNEL_RANGE_UNMAP_MAX_PAGES 256U
#define PTE_PRESENT 1ULL
#define PTE_READWRITE 2ULL
#define PTE_USER 4ULL
#define PTE_HUGE 128ULL
#define PTE_NX (1ULL << 63)
#define VMM_KERNEL_RANGE_ACTIVE 1U
#define VMM_KERNEL_RANGE_UNMAPPING 2U
#define PTE_FRAME_MASK 0x000ffffffffff000ULL
#define KERNEL_VMM_RANGE_BASE 0xffffc10000000000ULL
#define KERNEL_VMM_RANGE_LIMIT 0xffffc18000000000ULL
#define KERNEL_HEAP_BASE 0xffffc00000000000ULL
#define KERNEL_HEAP_LIMIT 0xffffc08000000000ULL
#define PHYS_MAP_BASE 0xffff800000000000ULL
#define PHYS_MAP_LIMIT 0x0000400000000000ULL
#define IOREMAP_BASE 0xffffc08000000000ULL
#define KERNEL_VIRT_BASE 0xffffffff80000000ULL
#define VMM_DIRECT_MAP_PML4_FIRST ((PHYS_MAP_BASE >> 39) & 0x1ffU)
#define VMM_DIRECT_MAP_PML4_LAST \
    (((PHYS_MAP_BASE + PHYS_MAP_LIMIT - 1U) >> 39) & 0x1ffU)
#define VMM_HEAP_PML4_INDEX ((KERNEL_HEAP_BASE >> 39) & 0x1ffU)
#define VMM_IOREMAP_PML4_INDEX ((IOREMAP_BASE >> 39) & 0x1ffU)
#define VMM_IMAGE_PML4_INDEX ((KERNEL_VIRT_BASE >> 39) & 0x1ffU)
typedef uintptr_t virt_addr_t;
typedef u64 phys_addr_t;
typedef struct { u64 entries[512]; } __attribute__((aligned(4096))) page_table_t;
typedef struct {
    virt_addr_t base;
    u64 page_count;
    u64 generation;
} vmm_kernel_range_t;
#define VMM_KERNEL_RANGE_RESERVATION_CAPACITY 128U
#define VMM_KERNEL_RANGE_PML4_INDEX \
    ((KERNEL_VMM_RANGE_BASE >> 39) & 0x1ffU)
typedef host_mutex_t spinlock_t;
typedef struct {
    virt_addr_t base;
    u64 page_count;
    u64 mapped_pages;
    u64 generation;
    u64 unmap_first_page;
    u64 unmap_page_count;
    u32 state;
} vmm_kernel_range_record_t;
static page_table_t *kernel_pml4;
static spinlock_t vmm_kernel_lock = HOST_MUTEX_INITIALIZER;
static spinlock_t vmm_kernel_range_lock = HOST_MUTEX_INITIALIZER;
static spinlock_t vmm_shootdown_lock = HOST_MUTEX_INITIALIZER;
static vmm_kernel_range_record_t vmm_kernel_ranges[
    VMM_KERNEL_RANGE_RESERVATION_CAPACITY];
static u64 vmm_kernel_range_next_generation = 1U;
static bool vmm_kernel_range_initialized = true;
static bool interrupts_enabled = true;
static u32 online_cpus = 2U;
static u32 held_spinlock_depth;
static bool owned_mapping_live;
static u32 owned_mapping_end_calls;
static bool shootdown_failure;
static bool catch_panic;
static jmp_buf panic_env;
static u64 local_invalidations;
static virt_addr_t last_invalidated_start;
static u64 last_invalidated_pages;
static host_barrier_t *shootdown_barrier;
static u64 spin_lock_irqsave(spinlock_t *lock) {
    assert(host_mutex_lock(lock) == 0); return 0;
}
static void spin_unlock_irqrestore(spinlock_t *lock, u64 flags) {
    assert(host_mutex_unlock(lock) == 0);
    if (lock == &vmm_shootdown_lock)
        interrupts_enabled = (flags & (1ULL << 9)) != 0;
}
static void panic(const char *message) {
    if (catch_panic)
        longjmp(panic_env, 1);
    fprintf(stderr, "%s\n", message); abort();
}
static page_table_t *vmm_table_from_phys(phys_addr_t physical) {
    return (page_table_t *)(uintptr_t)(physical & PTE_FRAME_MASK);
}
static bool phys_map_contains(phys_addr_t physical) {
    return physical != 0;
}
static u32 cpu_online_count(void) { return online_cpus; }
static u32 spinlock_depth_current(void) { return held_spinlock_depth; }
static bool vmm_interrupts_enabled(void) { return interrupts_enabled; }
static bool pmm_owned_frame_mapping_end(phys_addr_t frame) {
    assert(frame);
    if (frame == 0x7000U) {
        if (!owned_mapping_live)
            return false;
        owned_mapping_live = false;
        owned_mapping_end_calls++;
    }
    return true;
}
static bool vmm_shootdown_gate_acquire(u64 *saved_flags) {
    if (!interrupts_enabled) return false;
    assert(host_mutex_lock(&vmm_shootdown_lock) == 0);
    *saved_flags = 1ULL << 9;
    interrupts_enabled = false;
    return true;
}
static void vmm_invalidate_local_range(virt_addr_t start, u64 page_count) {
    local_invalidations += page_count;
    last_invalidated_start = start;
    last_invalidated_pages = page_count;
}
static void vmm_tlb_shootdown_locked(const u64 *targets,
                                     page_table_t *address_space,
                                     virt_addr_t start, u64 page_count,
                                     bool all_online) {
    (void)targets; (void)address_space;
    assert(all_online && page_count != 0);
    assert(page_count <= VMM_KERNEL_RANGE_UNMAP_MAX_PAGES);
    assert(start == last_invalidated_start &&
           page_count == last_invalidated_pages);
    if (shootdown_failure)
        panic("injected missing shootdown acknowledgment");
    if (shootdown_barrier) {
        int result = host_barrier_wait(shootdown_barrier);
        assert(result == 0 || result == HOST_BARRIER_SERIAL_THREAD);
        result = host_barrier_wait(shootdown_barrier);
        assert(result == 0 || result == HOST_BARRIER_SERIAL_THREAD);
    }
}
'''
for name in ['vmm_kernel_shared_pml4_index',
             'vmm_kernel_range_bounds_valid',
             'vmm_kernel_range_pml4_index',
             'vmm_kernel_range_record_empty',
             'vmm_kernel_range_record_valid',
             'vmm_kernel_range_mapping_end_locked',
             'vmm_kernel_range_authorizes_mapping_locked',
             'vmm_kernel_range_mapping_committed_locked',
             'vmm_kernel_range_reserve', 'vmm_kernel_heap_range_reserve',
             'vmm_kernel_range_release',
             'vmm_kernel_leaf_entry_locked', 'vmm_kernel_range_unmap']:
    kernel_range += function_definition('kernel/src/vmm.c', name)
kernel_range += r'''
static u64 table_entry(page_table_t *table) {
    return ((u64)(uintptr_t)table & PTE_FRAME_MASK) |
           PTE_PRESENT | PTE_READWRITE;
}
static void test_basic_and_stale_handles(void) {
    vmm_kernel_range_t first = {0}, second = {0}, replacement = {0};
    vmm_kernel_range_t stale;
    assert(vmm_kernel_range_reserve(1, &first));
    assert(first.base == KERNEL_VMM_RANGE_BASE && first.page_count == 1 &&
           first.generation != 0 && !(first.base & (VMM_PAGE_SIZE - 1)));
    assert(kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] == 0);
    u32 owner = ~(u32)0;
    assert(vmm_kernel_range_authorizes_mapping_locked(first.base, &owner));
    assert(owner < VMM_KERNEL_RANGE_RESERVATION_CAPACITY);
    assert(!vmm_kernel_range_authorizes_mapping_locked(first.base + 1U,
                                                       &owner));
    assert(!vmm_kernel_range_authorizes_mapping_locked(
        first.base + VMM_PAGE_SIZE, &owner));
    stale = first;
    assert(vmm_kernel_range_reserve(2, &second));
    assert(second.base == first.base + VMM_PAGE_SIZE);
    assert(vmm_kernel_range_release(&first));
    assert(first.base == 0 && first.page_count == 0 && first.generation == 0);
    assert(!vmm_kernel_range_release(&first));
    assert(vmm_kernel_range_reserve(1, &replacement));
    assert(replacement.base == stale.base &&
           replacement.generation != stale.generation);
    assert(!vmm_kernel_range_release(&stale));
    assert(vmm_kernel_range_release(&replacement));
    assert(vmm_kernel_range_release(&second));
}
static void test_rejection_and_capacity(void) {
    vmm_kernel_range_t invalid = {0}, held[128] = {{0}};
    vmm_kernel_range_t occupied = {0};
    bool was_initialized = vmm_kernel_range_initialized;
    page_table_t *saved_root = kernel_pml4;
    vmm_kernel_range_initialized = false;
    assert(!vmm_kernel_range_reserve(1, &invalid));
    vmm_kernel_range_initialized = was_initialized;
    kernel_pml4 = NULL;
    assert(!vmm_kernel_range_reserve(1, &invalid));
    kernel_pml4 = saved_root;
    assert(!vmm_kernel_range_reserve(0, &invalid));
    assert(!vmm_kernel_range_reserve(~(u64)0, &invalid));
    invalid.base = 1;
    assert(!vmm_kernel_range_reserve(1, &invalid));
    invalid = (vmm_kernel_range_t){0};
    assert(!vmm_kernel_range_release(&invalid));
    invalid = (vmm_kernel_range_t){
        .base = KERNEL_VMM_RANGE_BASE + 1U,
        .page_count = 1,
        .generation = 1
    };
    assert(!vmm_kernel_range_release(&invalid));
    invalid = (vmm_kernel_range_t){
        .base = KERNEL_VMM_RANGE_LIMIT,
        .page_count = 1,
        .generation = 1
    };
    assert(!vmm_kernel_range_release(&invalid));
    invalid = (vmm_kernel_range_t){
        .base = KERNEL_VMM_RANGE_BASE,
        .page_count = ~(u64)0,
        .generation = 1
    };
    assert(!vmm_kernel_range_release(&invalid));
    invalid = (vmm_kernel_range_t){
        .base = KERNEL_VMM_RANGE_BASE,
        .page_count = (KERNEL_VMM_RANGE_LIMIT - KERNEL_VMM_RANGE_BASE) /
                      VMM_PAGE_SIZE + 1U,
        .generation = 1
    };
    assert(!vmm_kernel_range_release(&invalid));
    invalid = (vmm_kernel_range_t){0};
    assert(!vmm_kernel_range_reserve(1, NULL));
    for (u32 i = 0; i < 128; i++)
        assert(vmm_kernel_range_reserve(1, &held[i]));
    assert(!vmm_kernel_range_reserve(1, &occupied));
    for (u32 i = 0; i < 128; i++)
        assert(vmm_kernel_range_release(&held[i]));
    assert(vmm_kernel_range_reserve(
        (KERNEL_VMM_RANGE_LIMIT - KERNEL_VMM_RANGE_BASE) / VMM_PAGE_SIZE,
        &occupied));
    assert(occupied.base == KERNEL_VMM_RANGE_BASE);
    assert(!vmm_kernel_range_reserve(1, &invalid));
    assert(vmm_kernel_range_release(&occupied));
}
static void test_exact_heap_tail_lease(void) {
    vmm_kernel_range_t range = {0}, overlapping = {0}, stale, replacement = {0};
    vmm_kernel_range_t ordinary = {0};
    virt_addr_t base = KERNEL_HEAP_BASE + 0x200000U;

    assert(vmm_kernel_heap_range_reserve(base, 4U, &range));
    assert(range.base == base && range.page_count == 4U && range.generation);
    stale = range;
    assert(!vmm_kernel_heap_range_reserve(base + VMM_PAGE_SIZE, 1U,
                                          &overlapping));
    assert(!vmm_kernel_heap_range_reserve(base + 1U, 1U, &overlapping));
    assert(!vmm_kernel_heap_range_reserve(KERNEL_HEAP_LIMIT, 1U,
                                          &overlapping));
    assert(!vmm_kernel_heap_range_reserve(KERNEL_HEAP_LIMIT - VMM_PAGE_SIZE,
                                          2U, &overlapping));
    assert(vmm_kernel_range_reserve(1U, &ordinary));
    assert(vmm_kernel_range_release(&ordinary));
    assert(vmm_kernel_range_release(&range));
    assert(!vmm_kernel_range_release(&stale));
    assert(vmm_kernel_heap_range_reserve(base, 4U, &replacement));
    assert(replacement.base == stale.base &&
           replacement.generation != stale.generation);
    assert(vmm_kernel_range_release(&replacement));
}
static void test_live_mapping_blocks_release(void) {
    vmm_kernel_range_t range = {0}, stale;
    page_table_t *pdpt, *pd, *pt;
    virt_addr_t first, second;
    u32 owner = ~(u32)0;
    assert(vmm_kernel_range_reserve(3, &range));
    first = range.base + VMM_PAGE_SIZE;
    second = range.base + 2U * VMM_PAGE_SIZE;
    pdpt = host_page_alloc(VMM_PAGE_SIZE);
    pd = host_page_alloc(VMM_PAGE_SIZE);
    pt = host_page_alloc(VMM_PAGE_SIZE);
    assert(pdpt && pd && pt);
    memset(pdpt, 0, VMM_PAGE_SIZE);
    memset(pd, 0, VMM_PAGE_SIZE);
    memset(pt, 0, VMM_PAGE_SIZE);
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = table_entry(pdpt);
    pdpt->entries[(first >> 30) & 0x1ffU] = table_entry(pd);
    pd->entries[(first >> 21) & 0x1ffU] = table_entry(pt);
    pt->entries[(first >> 12) & 0x1ffU] = 0x5000U | PTE_PRESENT | PTE_NX;
    pt->entries[(second >> 12) & 0x1ffU] = 0x6000U | PTE_PRESENT | PTE_NX;
    assert(vmm_kernel_range_authorizes_mapping_locked(first, &owner));
    vmm_kernel_range_mapping_committed_locked(owner);
    assert(vmm_kernel_range_authorizes_mapping_locked(second, &owner));
    vmm_kernel_range_mapping_committed_locked(owner);
    assert(!vmm_kernel_range_release(&range));
    stale = range;
    stale.generation++;
    assert(!vmm_kernel_range_unmap(&stale, 1, 1));
    assert(!vmm_kernel_range_unmap(&range, 3, 1));
    /* Full-range validation happens before any PTE is cleared. */
    assert(!vmm_kernel_range_unmap(&range, 0, 2));
    assert(pt->entries[(first >> 12) & 0x1ffU] & PTE_PRESENT);
    assert(!vmm_kernel_range_release(&range));
    assert(vmm_kernel_range_unmap(&range, 1, 1));
    assert(pt->entries[(first >> 12) & 0x1ffU] == 0);
    assert(!vmm_kernel_range_unmap(&range, 1, 1));
    assert(!vmm_kernel_range_unmap(&range, 0, 257));
    assert(local_invalidations == 1U &&
           last_invalidated_start == first &&
           last_invalidated_pages == 1U);
    assert(!vmm_kernel_range_release(&range));
    assert(vmm_kernel_range_unmap(&range, 2, 1));
    assert(pt->entries[(second >> 12) & 0x1ffU] == 0);
    assert(vmm_kernel_ranges[owner].mapped_pages == 0U);
    assert(vmm_kernel_range_release(&range));
    assert(!vmm_kernel_range_release(&stale));
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = 0;
    host_page_free(pdpt); host_page_free(pd); host_page_free(pt);
}
typedef struct {
    vmm_kernel_range_t *range;
    bool result;
} unmap_arg_t;
static void *unmap_worker(void *opaque) {
    unmap_arg_t *arg = opaque;
    arg->result = vmm_kernel_range_unmap(arg->range, 0, 1);
    return NULL;
}
static void test_unmapping_state_blocks_owners(void) {
    vmm_kernel_range_t range = {0};
    page_table_t *pdpt, *pd, *pt;
    host_barrier_t barrier;
    host_thread_t thread;
    unmap_arg_t arg = {&range, false};
    u32 owner = ~(u32)0;
    assert(vmm_kernel_range_reserve(1, &range));
    pdpt = host_page_alloc(VMM_PAGE_SIZE);
    pd = host_page_alloc(VMM_PAGE_SIZE);
    pt = host_page_alloc(VMM_PAGE_SIZE);
    assert(pdpt && pd && pt);
    memset(pdpt, 0, VMM_PAGE_SIZE);
    memset(pd, 0, VMM_PAGE_SIZE);
    memset(pt, 0, VMM_PAGE_SIZE);
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = table_entry(pdpt);
    pdpt->entries[(range.base >> 30) & 0x1ffU] = table_entry(pd);
    pd->entries[(range.base >> 21) & 0x1ffU] = table_entry(pt);
    pt->entries[(range.base >> 12) & 0x1ffU] =
        0x7000U | PTE_PRESENT | PTE_NX;
    owned_mapping_live = true;
    owned_mapping_end_calls = 0;
    assert(vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    vmm_kernel_range_mapping_committed_locked(owner);

    assert(host_barrier_init(&barrier, NULL, 2) == 0);
    shootdown_barrier = &barrier;
    assert(host_thread_create(&thread, unmap_worker, &arg) == 0);
    int result = host_barrier_wait(&barrier);
    assert(result == 0 || result == HOST_BARRIER_SERIAL_THREAD);
    assert(vmm_kernel_ranges[owner].state == VMM_KERNEL_RANGE_UNMAPPING);
    assert(owned_mapping_live && owned_mapping_end_calls == 0U);
    assert(!vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    assert(!vmm_kernel_range_release(&range));
    result = host_barrier_wait(&barrier);
    assert(result == 0 || result == HOST_BARRIER_SERIAL_THREAD);
    assert(host_thread_join(&thread) == 0);
    shootdown_barrier = NULL;
    assert(arg.result);
    assert(vmm_kernel_ranges[owner].state == VMM_KERNEL_RANGE_ACTIVE);
    assert(!owned_mapping_live && owned_mapping_end_calls == 1U);
    assert(vmm_kernel_range_release(&range));
    assert(host_barrier_destroy(&barrier) == 0);
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = 0;
    host_page_free(pdpt); host_page_free(pd); host_page_free(pt);
}
static void test_irq_disabled_remote_unmap_is_rejected(void) {
    vmm_kernel_range_t range = {0};
    page_table_t *pdpt, *pd, *pt;
    u32 owner = ~(u32)0;
    assert(vmm_kernel_range_reserve(1, &range));
    pdpt = host_page_alloc(VMM_PAGE_SIZE);
    pd = host_page_alloc(VMM_PAGE_SIZE);
    pt = host_page_alloc(VMM_PAGE_SIZE);
    assert(pdpt && pd && pt);
    memset(pdpt, 0, VMM_PAGE_SIZE);
    memset(pd, 0, VMM_PAGE_SIZE);
    memset(pt, 0, VMM_PAGE_SIZE);
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = table_entry(pdpt);
    pdpt->entries[(range.base >> 30) & 0x1ffU] = table_entry(pd);
    pd->entries[(range.base >> 21) & 0x1ffU] = table_entry(pt);
    pt->entries[(range.base >> 12) & 0x1ffU] =
        0x8000U | PTE_PRESENT | PTE_NX;
    assert(vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    vmm_kernel_range_mapping_committed_locked(owner);
    interrupts_enabled = false;
    assert(!vmm_kernel_range_unmap(&range, 0, 1));
    assert(pt->entries[(range.base >> 12) & 0x1ffU] & PTE_PRESENT);
    interrupts_enabled = true;
    held_spinlock_depth = 1U;
    assert(!vmm_kernel_range_unmap(&range, 0, 1));
    assert(pt->entries[(range.base >> 12) & 0x1ffU] & PTE_PRESENT);
    held_spinlock_depth = 0U;
    assert(vmm_kernel_range_unmap(&range, 0, 1));
    assert(vmm_kernel_range_release(&range));
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = 0;
    host_page_free(pdpt); host_page_free(pd); host_page_free(pt);
}
static void test_corrupt_lease_records_fail_closed(void) {
    vmm_kernel_range_t range = {0}, other = {0};
    vmm_kernel_range_record_t saved;
    u32 owner = ~(u32)0;
    assert(vmm_kernel_range_reserve(1, &range));
    assert(vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    saved = vmm_kernel_ranges[owner];
    vmm_kernel_ranges[owner].base = KERNEL_VMM_RANGE_LIMIT;
    assert(!vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    assert(!vmm_kernel_range_reserve(1, &other));
    assert(!vmm_kernel_range_release(&range));
    vmm_kernel_ranges[owner] = saved;
    vmm_kernel_ranges[owner].generation = 0;
    assert(!vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    assert(!vmm_kernel_range_reserve(1, &other));
    vmm_kernel_ranges[owner] = saved;
    assert(vmm_kernel_range_release(&range));
}
static void test_missing_shootdown_keeps_owned_frame_pinned(void) {
    vmm_kernel_range_t range = {0};
    page_table_t *pdpt, *pd, *pt;
    u32 owner = ~(u32)0;

    assert(vmm_kernel_range_reserve(1, &range));
    pdpt = host_page_alloc(VMM_PAGE_SIZE);
    pd = host_page_alloc(VMM_PAGE_SIZE);
    pt = host_page_alloc(VMM_PAGE_SIZE);
    assert(pdpt && pd && pt);
    memset(pdpt, 0, VMM_PAGE_SIZE);
    memset(pd, 0, VMM_PAGE_SIZE);
    memset(pt, 0, VMM_PAGE_SIZE);
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = table_entry(pdpt);
    pdpt->entries[(range.base >> 30) & 0x1ffU] = table_entry(pd);
    pd->entries[(range.base >> 21) & 0x1ffU] = table_entry(pt);
    pt->entries[(range.base >> 12) & 0x1ffU] =
        0x7000U | PTE_PRESENT | PTE_NX;
    assert(vmm_kernel_range_authorizes_mapping_locked(range.base, &owner));
    vmm_kernel_range_mapping_committed_locked(owner);
    owned_mapping_live = true;
    owned_mapping_end_calls = 0;
    shootdown_failure = true;
    catch_panic = true;
    if (setjmp(panic_env) == 0) {
        (void)vmm_kernel_range_unmap(&range, 0, 1);
        assert(!"unmap returned success without remote acknowledgment");
    }
    catch_panic = false;
    shootdown_failure = false;
    /* The mocked panic unwinds only for the test; production is fail-stop. */
    assert(host_mutex_unlock(&vmm_shootdown_lock) == 0);
    interrupts_enabled = true;
    assert(pt->entries[(range.base >> 12) & 0x1ffU] == 0);
    assert(vmm_kernel_ranges[owner].state == VMM_KERNEL_RANGE_UNMAPPING);
    assert(owned_mapping_live && owned_mapping_end_calls == 0U);
    assert(!vmm_kernel_range_release(&range));
    vmm_kernel_ranges[owner] = (vmm_kernel_range_record_t){0};
    kernel_pml4->entries[VMM_KERNEL_RANGE_PML4_INDEX] = 0;
    host_page_free(pdpt); host_page_free(pd); host_page_free(pt);
}
typedef struct {
    host_barrier_t *barrier;
    vmm_kernel_range_t *ranges;
    u32 index;
} worker_arg_t;
static void *reservation_worker(void *opaque) {
    worker_arg_t *arg = opaque;
    for (u32 round = 0; round < 40; round++) {
        vmm_kernel_range_t *range = &arg->ranges[arg->index];
        assert(vmm_kernel_range_reserve(3, range));
        int barrier_result = host_barrier_wait(arg->barrier);
        assert(barrier_result == 0 ||
               barrier_result == HOST_BARRIER_SERIAL_THREAD);
        for (u32 other = 0; other < 4; other++) {
            if (other == arg->index) continue;
            vmm_kernel_range_t *peer = &arg->ranges[other];
            assert(range->base + range->page_count * VMM_PAGE_SIZE <= peer->base ||
                   peer->base + peer->page_count * VMM_PAGE_SIZE <= range->base);
        }
        (void)host_barrier_wait(arg->barrier);
        assert(vmm_kernel_range_release(range));
        (void)host_barrier_wait(arg->barrier);
    }
    return NULL;
}
static void test_concurrent_reservations(void) {
    host_thread_t threads[4];
    host_barrier_t barrier;
    vmm_kernel_range_t ranges[4] = {{0}};
    worker_arg_t args[4];
    assert(host_barrier_init(&barrier, NULL, 4) == 0);
    for (u32 i = 0; i < 4; i++) {
        args[i] = (worker_arg_t){&barrier, ranges, i};
        assert(host_thread_create(&threads[i], reservation_worker,
                                  &args[i]) == 0);
    }
    for (u32 i = 0; i < 4; i++) assert(host_thread_join(&threads[i]) == 0);
    assert(host_barrier_destroy(&barrier) == 0);
}
static void test_generation_exhaustion(void) {
    vmm_kernel_range_t last = {0}, rejected = {0};
    vmm_kernel_range_next_generation = ~(u64)0;
    assert(vmm_kernel_range_reserve(1, &last));
    assert(last.generation == ~(u64)0);
    assert(vmm_kernel_range_release(&last));
    assert(!vmm_kernel_range_reserve(1, &rejected));
}
int main(void) {
    kernel_pml4 = host_page_alloc(VMM_PAGE_SIZE);
    assert(kernel_pml4);
    memset(kernel_pml4, 0, VMM_PAGE_SIZE);
    assert(vmm_kernel_shared_pml4_index(VMM_KERNEL_RANGE_PML4_INDEX));
    test_basic_and_stale_handles();
    test_rejection_and_capacity();
    test_exact_heap_tail_lease();
    test_live_mapping_blocks_release();
    test_unmapping_state_blocks_owners();
    test_irq_disabled_remote_unmap_is_rejected();
    test_corrupt_lease_records_fail_closed();
    test_missing_shootdown_keeps_owned_frame_pinned();
    test_concurrent_reservations();
    test_generation_exhaustion();
    host_page_free(kernel_pml4);
    puts("kernel virtual ranges: lease ownership, bounded unmap, validation, pending state, IRQ/spinlock context, and concurrency passed");
}
'''
run('vmm-kernel-range', kernel_range)


shootdown = r'''
#define SLAB_CORE_GUEST_TEST 1
#define CPU_MAX_COUNT 4U
#define VMM_CPU_MASK_WORDS ((CPU_MAX_COUNT + 63U) / 64U)
#define VMM_KERNEL_RANGE_UNMAP_MAX_PAGES 256U
#define VMM_TLB_SHOOTDOWN_TIMEOUT_US 10U
#define VMM_TLB_SHOOTDOWN_FALLBACK_SPINS 10U
#define IRQ_VECTOR_TLB_SHOOTDOWN 0xf1U
#define VMM_PAGE_SIZE 4096ULL
typedef uintptr_t virt_addr_t;
typedef struct page_table { u64 marker; } page_table_t;
typedef struct cpu_registers { u64 unused; } cpu_registers_t;
typedef struct {
    u32 index;
    u32 apic_id;
    bool online;
    page_table_t *current_pml4;
} cpu_local_t;
typedef struct {
    volatile u32 active;
    volatile page_table_t *address_space;
    volatile virt_addr_t invalidate_start;
    volatile u64 invalidate_pages;
    volatile u64 pending[VMM_CPU_MASK_WORDS];
    volatile u64 acknowledged[VMM_CPU_MASK_WORDS];
} vmm_tlb_shootdown_request_t;
typedef struct { u64 unused; } timer_monotonic_deadline_t;
static cpu_local_t cpus[CPU_MAX_COUNT];
static __thread u32 executing_cpu;
static page_table_t *kernel_pml4;
#define active_pml4 (cpu_current()->current_pml4)
static vmm_tlb_shootdown_request_t vmm_shootdown_request;
static volatile u64 vmm_range_test_ack_mask[VMM_CPU_MASK_WORDS];
static volatile u64 vmm_range_test_other_cr3_mask[VMM_CPU_MASK_WORDS];
static u32 invalidation_count[CPU_MAX_COUNT];
static virt_addr_t invalidation_address[CPU_MAX_COUNT];
struct cpu_registers;
static void vmm_tlb_shootdown_handler(struct cpu_registers *regs);
static cpu_local_t *cpu_current(void) { return &cpus[executing_cpu]; }
static u32 cpu_current_index(void) { return executing_cpu; }
static u32 cpu_count(void) { return CPU_MAX_COUNT; }
static cpu_local_t *cpu_by_index(u32 index) {
    return index < CPU_MAX_COUNT ? &cpus[index] : NULL;
}
static void cpu_relax(void) { }
static bool lapic_enabled(void) { return true; }
static void vmm_reload_current_cr3(void) { }
static bool timer_monotonic_deadline_start(timer_monotonic_deadline_t *d,
                                           u64 timeout) {
    (void)d; (void)timeout; return true;
}
static bool timer_monotonic_deadline_expired(
    const timer_monotonic_deadline_t *d) { (void)d; return false; }
static void panic(const char *message) { fprintf(stderr, "%s\n", message); abort(); }
static void vmm_invalidate_local_range(virt_addr_t start, u64 pages) {
    assert(pages && pages <= VMM_KERNEL_RANGE_UNMAP_MAX_PAGES);
    invalidation_count[executing_cpu] += (u32)pages;
    invalidation_address[executing_cpu] = start;
}
static bool vmm_send_test_ipi(u32 target) {
    u32 saved_cpu = executing_cpu;
    assert(target < CPU_MAX_COUNT && cpus[target].online);
    executing_cpu = target;
    vmm_tlb_shootdown_handler(NULL);
    executing_cpu = saved_cpu;
    assert(__atomic_load_n(&vmm_shootdown_request.acknowledged[target / 64U],
                           __ATOMIC_ACQUIRE) & (1ULL << (target % 64U)));
    assert(invalidation_count[target] == 1U);
    return true;
}
static bool lapic_send_fixed_ipi(u32 apic_id, u8 vector) {
    assert(vector == IRQ_VECTOR_TLB_SHOOTDOWN);
    return vmm_send_test_ipi(apic_id);
}
'''
for name in ['vmm_cpu_mask_empty', 'vmm_tlb_acknowledged',
             'vmm_tlb_shootdown_locked', 'vmm_tlb_shootdown_handler',
             'vmm_kernel_range_guest_test_copy_shootdown_masks']:
    shootdown += function_definition('kernel/src/vmm.c', name)
shootdown += r'''
int main(void) {
    u64 ack[VMM_CPU_MASK_WORDS] = {0};
    u64 other[VMM_CPU_MASK_WORDS] = {0};
    page_table_t kernel = {1}, remote_other = {2};
    kernel_pml4 = &kernel;
    cpus[0] = (cpu_local_t){.index = 0, .apic_id = 0, .online = true,
                            .current_pml4 = &kernel};
    cpus[1] = (cpu_local_t){.index = 1, .apic_id = 1, .online = true,
                            .current_pml4 = &remote_other};
    cpus[2] = (cpu_local_t){.index = 2, .apic_id = 2, .online = false};
    executing_cpu = 0;

    /* A malformed request is not acknowledged before invalidation. */
    __atomic_store_n(&vmm_shootdown_request.pending[0], 2U, __ATOMIC_RELAXED);
    __atomic_store_n(&vmm_shootdown_request.acknowledged[0], 0U,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&vmm_shootdown_request.invalidate_start, 0x1000U,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&vmm_shootdown_request.invalidate_pages, 257U,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&vmm_shootdown_request.active, 1U, __ATOMIC_RELEASE);
    executing_cpu = 1;
    vmm_tlb_shootdown_handler(NULL);
    executing_cpu = 0;
    assert(!vmm_shootdown_request.acknowledged[0] && !invalidation_count[1]);
    __atomic_store_n(&vmm_shootdown_request.active, 0U, __ATOMIC_RELEASE);

    vmm_invalidate_local_range(0xffffc10000000000ULL, 1U);
    vmm_tlb_shootdown_locked(NULL, NULL, 0xffffc10000000000ULL, 1U, true);
    vmm_kernel_range_guest_test_copy_shootdown_masks(
        ack, other, VMM_CPU_MASK_WORDS);
    assert(invalidation_count[0] == 1U && invalidation_count[1] == 1U);
    assert(invalidation_address[0] == 0xffffc10000000000ULL &&
           invalidation_address[1] == invalidation_address[0]);
    assert(ack[0] == 3U && other[0] == 2U);
    puts("kernel TLB shootdown: shared-range invlpg, remote different-CR3 acknowledgment, and malformed-request rejection passed");
}
'''
run('vmm-kernel-shootdown', shootdown)


smp_failure = r'''
#include <stdio.h>
typedef unsigned int u32;
typedef enum { SMP_AP_MAILBOX_PREPARED, SMP_AP_MAILBOX_STARTED,
               SMP_AP_MAILBOX_ONLINE, SMP_AP_MAILBOX_FAILED }
    smp_ap_mailbox_state_t;
typedef struct { u32 apic_id; } cpu_local_t;
typedef struct { volatile smp_ap_mailbox_state_t state; } smp_ap_runtime_t;
static u32 cpu_offline_calls;
static bool still_online = true;
static void smp_store_state(volatile smp_ap_mailbox_state_t *state,
                            smp_ap_mailbox_state_t value) {
    __atomic_store_n(state, value, __ATOMIC_RELEASE);
}
void cpu_mark_offline(cpu_local_t *cpu) {
    (void)cpu;
    cpu_offline_calls++;
    still_online = false;
}
#define KERNEL_BOOT_DEBUG_LOG(...) fprintf(stderr, __VA_ARGS__)
'''
smp_failure += function_definition('kernel/src/smp.c', 'smp_mark_failed')
smp_failure += r'''
int main(void) {
    cpu_local_t ap = {.apic_id = 7U};
    smp_ap_runtime_t runtime = {.state = SMP_AP_MAILBOX_STARTED};
    smp_mark_failed(&ap, &runtime, "online timeout");
    assert(runtime.state == SMP_AP_MAILBOX_FAILED);
    assert(still_online && cpu_offline_calls == 0U);
    puts("SMP startup timeout: a possibly running AP remains in shootdown targets");
}
'''
run('smp-startup-failure-membership', smp_failure)
