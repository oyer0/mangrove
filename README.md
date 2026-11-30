# Mangrove

Mangrove is an operating system for x86-64 computers, written primarily in C.
It has its own UEFI loader, Pith kernel, loam C library, and native userspace.
It does not use Linux or another existing kernel. The aim is to build a usable
desktop operating system.

![Mangrove running the about command in Shoot](documentation/assets/mangrove-info.png)

## Features

- UEFI boot and native Ring 3 processes, with syscalls, virtual memory,
  scheduling, IPC, and process management.
- USB and block storage, GPT, a VFS, and MGFS, FAT32, and exFAT filesystems.
- Shoot shell, Reed text editor, and services for devices, volumes, sessions,
  identity, logging, and networking.
- Ethernet and IPv4 networking with ICMP, UDP, TCP, DNS, and DHCP. Current PCI
  network drivers support E1000 and RTL8168 devices.
- A native C library with a bounded GNU C17 subset; it is not a complete hosted
  C17 implementation.

## Building

Mangrove uses GNU Make, GCC, GNU Binutils, and MinGW-w64. Choose your
[development-host setup](documentation/README.md#development-host-support)
before building. Linux is fully supported and recommended. Windows supports
building, running, and guest experimentation. macOS support is experimental.

On Linux, build and boot the persistent development image with:

```sh
make -j4 binaries
make run
```

`make run` updates the development image and boots it in QEMU with OVMF.
See the [build and image guide](documentation/development/build-and-images.md)
for image targets and accelerator selection.

## Testing

Mangrove Test Suite (MTS) runs host tests, MFQS filesystem qualification,
native guest programs, QEMU runners, and independent media checkers. On Linux:

```sh
make test
make test-guest
```

`make test` runs the host profile. `make test-guest` runs the standard QEMU
guest profile. QEMU testing does not qualify physical hardware, SMP, or
power-loss behavior. See the [MTS documentation](documentation/development/test-suite.md).

## Documentation

See the [documentation index](documentation/README.md).

## License

Project-owned source is licensed under GPL-3.0-or-later; see [LICENSE](LICENSE).
Third-party data and assets retain their own licenses and provenance.
