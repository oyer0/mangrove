# Mangrove documentation

This index links to current system behavior, user guides, and development
procedures. Source code is authoritative for implementation details.

## Development-host support

Linux is fully supported and recommended for Mangrove source development and
testing. Windows is supported primarily for building, running, and experimenting
with Mangrove, including testing inside the guest OS; host toolchain and
diagnostic differences make it unsuitable as the recommended active source
development host. macOS is experimental and has not been thoroughly tested.
Read the host setup guides for verified capabilities and platform-specific
limits.

## User guides

- [Windows development setup](development/windows.md): supported build, run,
  and guest experimentation workflow, including host-test diagnostic limits.

- [Shoot shell](shell/README.md): overview and supported execution model.
  - [Command language](shell/language.md): quoting, variables, blocks, scripts,
    command execution, and output redirection.
  - [Interactive use](shell/interactive.md): line editing, completion,
    configuration, and prompts.
  - [Command history](shell/history.md): in-memory history, persistence, and
    concurrent-session behavior.
- [Reed editor](editor/README.md): editing, file handling, safe saving, and
  current text limits.
- [Native command reference](userspace/commands.md): installed commands,
  administrative utilities, services, and development-only programs.
- [Command documentation style](development/command-documentation.md):
  authoring conventions and structure for quick help and installed manuals.
- [Application directories](userspace/application-directories.md): per-user
  settings, data, state, and cache path conventions.
- [Read-only text pager](userspace/text-pager.md): shared full-screen wrapping,
  navigation, search, and resource limits for text viewers.
- [Session clipboard](architecture/clipboard.md): public MIME-aware clipboard API,
  atomic chunked transfers, session isolation and resource limits.
- [Terminal behavior](architecture/terminal.md): console input, framebuffer
  rendering, terminal-control ABI, and compatibility limits.

## System architecture

- [Design principles](design-principles.md): engineering priorities, interface
  boundaries, and user control.
- [Boot flow](architecture/boot.md): UEFI root selection, kernel loading, and
  handoff.
- [USB device support](architecture/usb.md): xHCI enumeration, class binding,
  and unsupported-device policy.
- [Memory layout](architecture/memory.md): kernel regions, bootstrap mappings,
  and process address spaces.
- [Kernel allocator architecture proposal](architecture/kernel-allocator-proposal.md):
  a candidate design for small-object allocation; it does not describe the
  current implementation.
- [Processes and syscalls](architecture/processes-and-syscalls.md): process,
  handle, executable, CWD, pathname, and checked-I/O contracts.
- [Cryptographic random bytes](architecture/randomness.md): native CSPRNG API,
  DRBG construction, hardware-source assumptions, and verification limits.
- [SMP architecture](architecture/smp.md): CPU discovery, AP startup,
  per-CPU state, scheduling, and current synchronization boundaries.
- [IPC and supervision](architecture/ipc-services.md): endpoints, request
  context, service definitions, and Sprout policy.
- [Userland services](services/README.md): boot-to-userspace relationships,
  login, storage, networking, logging, and device policy.
- [Identity and authorization](security/identity-and-authorization.md):
  accounts, sessions, privileges, and PASS.
- [System CA root store](security/ca-trust-store.md): packaged Mozilla-derived
  root bundle, provenance, permissions, update process, and TLS trust boundary.
- [mgTLS foundation](security/mgtls.md): wolfSSL 5.9.4 provenance, native
  platform integration, enabled TLS 1.3/crypto build profile, and current
  security boundaries.
- [Network architecture](network/architecture.md): kernel networking,
  networkd policy, configuration, and client interfaces.
- [DHCP lifecycle](network/dhcp-lease.md): lease ownership and timers.
- [C runtime, time, and text](architecture/c-runtime.md): loam interfaces,
  ABI, supported behavior, and limitations.
- [Userspace synchronization](architecture/userspace-synchronization.md): C17
  atomics, process-local wait/wake, mutexes, condition variables, and limits.
- [Kernel timekeeping](kernel/timekeeping.md): monotonic and realtime clocks.

## Design proposals

- [Interactive text design](design/interactive-text.md): current interaction
  contracts and proposed keyboard, Unicode, and clipboard extensions; it is
  not an implementation contract.

## Storage and filesystems

- [System image layout](storage/image-layout.md): GPT roles, root hierarchy,
  services, and image variants.
- [Storage lifecycle](storage/lifecycle.md): block identity, discovery,
  mounting, authorization, removal, and recovery ownership.
- [MGFS](filesystem/mgfs/README.md): native filesystem behavior and supported
  operations.
  - [MGFS on-disk format](filesystem/mgfs/format.md).
  - [MGFS volume labels](filesystem/mgfs/labels.md).
- [FAT32 names](filesystem/fat32/names.md): Unicode comparison and imported
  short-name policy.
- [FAT32 labels](filesystem/fat32/labels.md): label mutation and recovery.
- [FAT32 replacement and sync](filesystem/fat32/replacement.md): conditional
  replacement and flush limits.
- [exFAT](filesystem/exfat/README.md): supported layouts, operations, and
  resource limits.
  - [exFAT up-case table provenance](filesystem/exfat/upcase-provenance.md).

## Build and qualification

- [Build and image pipeline](development/build-and-images.md): targets,
  generated inputs, image population, and QEMU topology.
- [Compact USB flashing](development/usb-flashing.md): explicit Linux device
  admission, confirmation, GPT relocation, and bounded verification.
- [ThinkPad X250 hardware profile](development/x250-hardware-profile.md):
  X250 inventory, firmware profile, and physical image evidence.
- [Physical boot-test preparation and recovery](development/physical-test-recovery.md):
  reusable preflight, evidence, and recovery procedure for physical targets.
- [Linux setup](development/linux.md).
- [macOS setup](development/macos.md).
- [Trace-capable QEMU](development/qemu-trace.md): source verification,
  local build configuration, and capability checks for guest qualification.
- [Mangrove Test Suite](development/test-suite.md): host and guest profiles,
  commands, evidence, and result states.
- [Focused test coverage](development/tests.md): host regressions and fixture
  boundaries.
- [GitHub Issues](https://github.com/oyer0/mangrove/issues): canonical tracker
  for confirmed bugs and actionable unresolved engineering problems.
- [Filesystem qualification](development/filesystem-qualification.md): MFQS
  model, campaigns, replay, and checker boundaries.
- [Native filesystem stress tool](development/native-filesystem-stress.md):
  host and guest `fsstress` use.
- [Native filesystem integration qualification](development/integration-qualification.md).
- [MGFS guest persistence](development/guest-filesystem.md).
- [Safe-file and application qualification](development/guest-safe-files.md).
- [Secondary-volume qualification](development/guest-secondary-volumes.md).
- [Device lifetime and recovery qualification](development/guest-device-lifetime.md).
- [MGFS directory traversal measurements](development/mgfs-traversal-performance.md).
- [FAT metadata measurements](development/fat-metadata-performance.md).
