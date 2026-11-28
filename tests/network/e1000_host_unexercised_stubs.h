/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#ifdef _WIN32
/* MinGW COFF retains the driver's initialization and teardown COMDATs in
 * in-memory E1000 fixtures. These kernel and hardware services are outside
 * the exercised transmit/receive paths. Abort if that changes instead of
 * simulating hardware or making an untested path appear successful. */
#include <stdio.h>
#include <stdlib.h>

static _Noreturn void unexpected_e1000_fixture_service(const char *name)
{
    fprintf(stderr, "unexpected E1000 fixture service: %s\n", name);
    abort();
}

u8 pci_read_config8(const pci_device_t *device, u8 offset)
{
    (void)device; (void)offset;
    unexpected_e1000_fixture_service("pci_read_config8");
}

bool irq_register_vector(u8 vector, irq_handler_t handler)
{
    (void)vector; (void)handler;
    unexpected_e1000_fixture_service("irq_register_vector");
}

cpu_local_t *cpu_by_index(u32 index)
{
    (void)index;
    unexpected_e1000_fixture_service("cpu_by_index");
}

u16 acpi_irq_flags(u8 irq)
{
    (void)irq;
    unexpected_e1000_fixture_service("acpi_irq_flags");
}

u32 acpi_irq_to_gsi(u8 irq)
{
    (void)irq;
    unexpected_e1000_fixture_service("acpi_irq_to_gsi");
}

bool ioapic_route_gsi(u32 gsi, u8 vector, u8 apic_id, u16 flags)
{
    (void)gsi; (void)vector; (void)apic_id; (void)flags;
    unexpected_e1000_fixture_service("ioapic_route_gsi");
}

void kprint_debug(const char *format, ...)
{
    (void)format;
    unexpected_e1000_fixture_service("kprint_debug");
}

bool net_unregister_device(net_device_t *device)
{
    (void)device;
    unexpected_e1000_fixture_service("net_unregister_device");
}

void irq_unregister_vector(u8 vector)
{
    (void)vector;
    unexpected_e1000_fixture_service("irq_unregister_vector");
}

const pci_device_t *pci_get_device(u32 index)
{
    (void)index;
    unexpected_e1000_fixture_service("pci_get_device");
}

u32 pci_get_device_count(void)
{
    unexpected_e1000_fixture_service("pci_get_device_count");
}

phys_addr_t pmm_alloc_frame(void)
{
    unexpected_e1000_fixture_service("pmm_alloc_frame");
}

void *phys_to_virt(phys_addr_t physical)
{
    (void)physical;
    unexpected_e1000_fixture_service("phys_to_virt");
}

void pmm_free_frame(phys_addr_t frame)
{
    (void)frame;
    unexpected_e1000_fixture_service("pmm_free_frame");
}

bool timer_monotonic_deadline_start(timer_monotonic_deadline_t *deadline,
                                    u64 microseconds)
{
    (void)deadline; (void)microseconds;
    unexpected_e1000_fixture_service("timer_monotonic_deadline_start");
}

bool timer_monotonic_deadline_expired(timer_monotonic_deadline_t *deadline)
{
    (void)deadline;
    unexpected_e1000_fixture_service("timer_monotonic_deadline_expired");
}

bool netdev_transmit(net_device_t *device, const void *frame, usize length)
{
    (void)device; (void)frame; (void)length;
    unexpected_e1000_fixture_service("netdev_transmit");
}

void spinlock_init(spinlock_t *lock)
{
    (void)lock;
    unexpected_e1000_fixture_service("spinlock_init");
}

bool pci_enable_memory_busmaster(const pci_device_t *device)
{
    (void)device;
    unexpected_e1000_fixture_service("pci_enable_memory_busmaster");
}

pci_bar_t pci_get_bar(const pci_device_t *device, u8 bar)
{
    (void)device; (void)bar;
    unexpected_e1000_fixture_service("pci_get_bar");
}

void *vmm_map_mmio(phys_addr_t physical_address, u64 size)
{
    (void)physical_address; (void)size;
    unexpected_e1000_fixture_service("vmm_map_mmio");
}

bool vmm_ioremap_contains(const void *address)
{
    (void)address;
    unexpected_e1000_fixture_service("vmm_ioremap_contains");
}

bool net_register_device(net_device_t *device)
{
    (void)device;
    unexpected_e1000_fixture_service("net_register_device");
}

#ifdef E1000_FIXTURE_STUB_RECEIVE_LINK
void net_receive_frame(net_device_t *device, const u8 *frame, usize length)
{
    (void)device; (void)frame; (void)length;
    unexpected_e1000_fixture_service("net_receive_frame");
}

bool net_device_set_link(net_device_t *device, bool known, bool up)
{
    (void)device; (void)known; (void)up;
    unexpected_e1000_fixture_service("net_device_set_link");
}
#endif
#endif
