# Mangrove Test Suite (MTS)

## Development-host coverage

Linux is fully supported and recommended for development and testing. Windows
is supported primarily for building, running, and guest OS experimentation;
its host-test diagnostics differ because native MinGW GCC has no LeakSanitizer
runtime and CDB `!heap -l` scans process heaps rather than all allocation
mechanisms. macOS is experimental and not thoroughly tested. Host results are
reported with their actual platform and diagnostic profile; a pass on one host
does not imply identical diagnostic coverage on another. See the [Linux
setup](linux.md), [Windows setup](windows.md), and [macOS
setup](macos.md) guides for verified capabilities and limits.

`make test-ps2-keyboard` exercises production i8042 setup, translated scancodes,
IRQ dispatch, common EOI handling and keyboard delivery against host port-I/O
fixtures, including missing hardware, bounded ACK/RESEND failures, AUX reply
demultiplexing, concurrent USB reports and 12,000 rapid make/break cycles with
interleaved AUX packets. It runs with diagnostic counters both off and on and
is also a prerequisite of `make test-terminal`.
The [keyboard transport contract](../architecture/terminal.md) describes the
supported event model and remaining limitations. Its protocol references are
the IBM *Personal System/2 Hardware Interface Technical Reference*, May 1988,
Keyboard and Auxiliary Device Controller / Keyboards sections
([archived vendor reference](https://ftpmirror.your.org/pub/misc/bitsavers/pdf/ibm/pc/ps2/Personal_System_2_Hardware_Interface_Technical_Reference_May88.pdf)),
and the [ACPI FADT IA-PC boot architecture flags](https://uefi.org/specs/ACPI/6.5/05_ACPI_Software_Programming_Model.html#ia-pc-boot-architecture-flags).

For native command-delivery qualification, build an isolated compact USB image
and run:

```sh
make -j4 BUILD_DIR=build/keyboard-guest usb-image
python3 tests/guest/guest_keyboard_test.py \
  --image build/keyboard-guest/Mangrove/MangroveUSB.img --accel kvm
```

This runner boots copies of that image with PS/2 only, USB only (i8042 disabled),
and both devices. It injects keystrokes, requires return to Shoot's prompt,
then checks the exact marker and `help`/`list` output files offline after QEMU
exits. Twenty further rounds type a varying alphabet/digit payload into
separate files, each checked byte for byte after QEMU stops; `--rounds` sets
1–100 rounds. It does not treat an idle prompt or echoed command as success. Firmware
discovery and `OVMF_CODE_SOURCE`/`OVMF_VARS_SOURCE` overrides follow the normal
guest runners. `--mode` selects one topology. `--output` must be new and retains
screenshots, command outputs and reports; successful runs remove their copied
disk and firmware variables. Omitted output uses an owned disposable workspace.
KVM results do not establish physical keyboard behavior.

`--inject-aux` additionally pauses emulated CPUs after the initial commands,
uses QEMU's test I/O interface to place an AUX-tagged byte into the i8042 output
buffer with command D3, and resumes execution. No host code consumes the byte:
the test requires the guest's IRQ12 receiver to clear OBF before sustained
typing resumes. It preserves other controller bits and records the before/after
status. This catches the former unowned-AUX stall through real emulated
controller/interrupt delivery. It is skipped for the topology without i8042.
Only isolated virtual hardware is manipulated; the guest kernel contains no
fault-injection control. `PS2_INPUT_DIAGNOSTICS=1` enables the live footer
described in the terminal contract.

Host and guest tests are grouped by subsystem under `tests/`: `development/`,
`kernel/`, `memory/`, `network/`, `storage/`, `terminal/`, `userspace/`, and
`guest/`.
Filesystem coverage is split into `filesystems/{mgfs,fat32,exfat,vfs,stress,mfqs}/`;
reusable harness code lives in `shared/`. Public Make targets and their suite
membership are unchanged by this layout.

MTS is the umbrella for Mangrove's existing host regressions, native test
applications, model-based filesystem qualification, QEMU acceptance runners,
independent media checkers and specialist diagnostics. It organizes their
execution; each existing tool retains its own model, assertions and evidence.

## Routine and comprehensive commands

On Linux use GNU `make`. On macOS use Homebrew GNU `gmake`. On Windows use
the [PowerShell entry point](windows.md) or GNU Make with the documented
local toolchain environment. See [focused tests](tests.md) for host
dependencies. Guest profiles also need usable QEMU firmware, independent
filesystem tools and, for the math oracle, compatible MPFR and MPC libraries.

| Command | Required work | Cost and exclusions |
| --- | --- | --- |
| `make test` | Existing host groups, in their established order, plus inexpensive MTS orchestration controls. Includes focused libc bounds regressions, MFQS fixed/quick/extended/replay/negative controls and host fsstress tests. | No guest boots. This is the full current host profile, not a reduced smoke profile. |
| `make test-guest` | Isolated forced UTC-trusted build; one root-MGFS create/second-boot verify/wrong-content campaign; one complete secondary-volume campaign per MGFS/FAT32/exFAT. | 27 boots, including secondary read-only, authorization, missing service/device/label and wrong-content controls. Not a quick command. No randomized guest stress, application UI, hotplug or injected recovery faults. |
| `make test-guest MTS_COMPREHENSIVE=1` | Isolated build and all comprehensive guest groups. | Same guest matrix and disk budget as `test-all`. |
| `make test-all` | Host suite; isolated forced build; comprehensive guest groups listed below. | Roughly 140 boots, potentially hours under TCG. Explicitly expensive; hardware/manual tools remain excluded. |

All aggregate groups run serially, including their QEMU campaigns. A guest
build uses `-B -j4`, `RTC_UTC_TRUST=1` and existing `binaries fstest fsstress
fsstress-host mkmgfs mgfsck` targets. Guests explicitly use a UTC RTC. No
canonical image target is invoked. Linux guest profiles require KVM by default
and fail with an actionable diagnostic if it is unavailable. Windows defaults
to WHPX and supported Intel macOS hosts to HVF, with TCG selected when those
accelerators are unavailable. An explicitly selected backend must pass
preflight before guest setup.
Use `MTS_ACCEL` for MTS, the corresponding `*_ACCEL` variable for individual
Make targets, or `--accel` for direct Python runners.

```sh
ASAN_OPTIONS=detect_leaks=0 make test
make test-guest MTS_OUTPUT="$PWD/build/mts-guest-example"
make test-guest MTS_ACCEL=tcg       # Explicit TCG portability/debug run
make test-all MTS_OUTPUT="$PWD/build/mts-comprehensive-example"
make test-mts                    # Cheap orchestration controls only
```

### Windows host profiles

Ordinary Windows `make test` and the host part of `make test-all` run the
GCC ASan/UBSan controls and schedule `host-asan-<group>` once per host
group. CDB and its symbol cache are only needed for the supplemental profile.

To add the supplemental profile, use `make test MTS_WINDOWS_HEAP=1` or
`make test-all MTS_WINDOWS_HEAP=1`. In PowerShell, use
`.\build-windows.ps1 -Task test -WindowsHeap`. Make runs the CDB controls
before MTS. When invoking `mts.py` directly in the configured environment,
run `make check-host-windows-heap` first, then pass `--windows-heap` with
`host` or `all`.

The supplemental profile adds `host-heap-<group>` with UBSan and CDB's
exit-time `!heap -l` reachability scan. ASan's address-space layout prevents
that scan from completing. Both profiles run the same group commands and retain
their assertions and oracles. The heap profile uses `build/windows-host-heap`
to keep its objects and archives separate from the ordinary profile.

The Windows heap-profile `test-history` group has a two-hour deadline for its
MGFS fault-injection cases and independent checker runs under CDB. It remains
unverified in the supplemental heap profile. An interrupted run is incomplete.

The Windows heap profile detects unreachable busy allocations in the native
process heaps used by MinGW `malloc`, including direct and parent-linked
indirect leaks; it also checks that globally reachable allocations are not
reported. It is a native reachability check, not GCC LeakSanitizer, and it
does not provide allocation-site stack traces. Raw `VirtualAlloc` regions and
custom arenas are outside both this process-heap scan and ordinary GCC
LeakSanitizer interception. Explicit ownership tests cover those mechanisms.
When the supplemental profile is selected, the CDB controls and each marked
fixture scan are required. A missing debugger, mismatched symbols, incomplete
scan, or detected leak prevents a passing supplemental result.

CDB scans apply to marked native test executables launched by the shared host
process helper. A test that loads a shared library into its Python interpreter
does not create a separate scan target; the existing password fixture uses
that form and does not allocate heap storage in its production-code calls.

`MTS_OUTPUT` must name a new directory and explicitly retains the complete
aggregate evidence. Without it, MTS uses a unique temporary workspace under
the selected temporary root (`build/test-tmp` for Make's default; an explicitly
configured `TMPDIR` is honored); completed output is removed after the final
summary is recorded to stdout. Direct Python invocation without `TMPDIR` uses
`build/test-workspaces`. Use `MTS_RETAIN_ARTIFACTS=1` to keep the complete run
under `build/test-retained`. Aggregate runs set `TMPDIR` to their private
`tmp` subdirectory. Free-space admission is 8 GiB for host
or standard guest, 64 GiB for comprehensive execution. These are conservative
admission budgets, not measured peak usage or guarantees against other writers
exhausting the disk. Individual runners also enforce their existing budgets.
On Windows, guest MTS needs `MTS_OUTPUT` or the selected temporary root on the
checkout volume because the isolated build uses a path relative to the checkout.
Do not run independent campaigns concurrently against the same build or media.

Make host-test executables are generated under the ignored `build/host-tests/`
directory, and compiler/Python scratch defaults to `build/test-tmp/`. Set
`TMPDIR` explicitly to select another scratch filesystem; Make requires at
least 64 MiB free there before starting and does not clean that caller-selected
directory. Named host-test executables are bounded build outputs, not scratch;
`make clean` removes them. Guest build caches use separate named
directories under `build/guest-builds/`, while disposable guest images and
firmware-variable copies use unique runner-owned workspaces. Standalone guest
workflows check available space before creating large media. Successful runs
remove owned disposable media after shutdown and independent checking; failure
bundles are written to `build/test-failures/`. A workspace left with
`.mangrove-test-workspace.json` is an interrupted run: check that its recorded
process and any child QEMU instance have stopped before manually removing it.
Never use broad `/tmp` cleanup to recover space.

The aggregate CLI is `python3 tests/guest/mts.py host|guest|all`. It also accepts
`--make`, `--output`, `--retain-artifacts`, `--accel`, `--ovmf-code` and
`--ovmf-vars`. Make supplies its existing `OVMF_CODE_SOURCE` and
`OVMF_VARS_SOURCE`. Required host tools
include GNU compilers/binutils and Python; guest/media groups additionally need
QEMU x86-64, OVMF, dosfstools, mtools and exfatprogs. On Debian media
tools may live under `/usr/sbin`, which MTS adds to its child search path.
Makefile toolchain admission still happens before the orchestration starts;
a parse-time toolchain failure has a Make diagnostic and no MTS report.

## Inventory and individual entry points

All test programs and host tooling below are development-only unless identified
as normal OS applications. `fstest`, `fsstress`, `nettest` and `hello` have
explicit build targets and are absent from the normal payload manifest.

| Tool / location | Execution and responsibility | Entry point |
| --- | --- | --- |
| `userspace/fstest/{main,volume,safe,stress}.c` | Native Ring 3 fixed integration scenarios and supervision: syscall results, volume authority/lifetimes, recovery inspection, Reed/Shoot workflows, child completion. Its stress module supervises a separate fsstress child. | `make fstest`; installed explicitly by guest runners. |
| `userspace/fsstress/` | Portable C17 planner/model/engine with native and POSIX adapters. Seeded lifecycle/content/namespace checking, compact traces, replay and persisted verification. Public native calls in the guest; ordinary host filesystem calls on Debian. | `make fsstress fsstress-host`, `make test-fsstress`; [stress guide](native-filesystem-stress.md). |
| `tests/filesystems/mfqs/` and `tests/filesystems/mfqs/mfqs_test.py` | MFQS: independent Python expected-content/namespace model, generated and fixed traces, evidence witnesses and complete production VFS/MGFS/FAT32/exFAT units with controlled host dependencies. Includes real teardown/remount and historical bad-driver controls, not a guest boot. | `make test-mfqs`; [MFQS guide](filesystem-qualification.md). |
| `tests/filesystems/stress/` and `tests/shared/fsstress_oracle.py` | Host C known-answer/model and actual POSIX-adapter tests, controlled transport failures, separate Python oracle and strict trace/result validation. | `make test-fsstress`. |
| `tests/{kernel,memory,network,storage,filesystems,userspace,terminal}/` and related C fixtures | Focused production-path host regressions, often ASan/UBSan and deterministic failure/concurrency injection. Some compile complete production units; others extract functions with controlled dependencies. | Subsystem targets below; [fixture boundaries](tests.md). |
| `tests/guest/*_evidence_test.py`, `tests/guest/artifact_lifecycle_test.py`, `tests/guest/mts_test.py` | Controlled regressions for qualification evidence, owned-workspace cleanup, failure retention, interruption, concurrency and orchestration controls. These tests themselves are not guest execution. | `test-dev-tools`, `test-fsstress`, `test-mts`. |
| `tools/physical_qualification.py`, `tests/development/physical_qualification_test.py` | Create new physical-run report revisions without overwriting earlier files; validate source/build/evidence hashes, operator confirmation, required stage outcomes, recovery state and explicit result transitions. Synthetic reports only; the tool neither accesses devices nor assigns physical results. | `make test-physical-qualification`; [physical test/recovery procedure](physical-test-recovery.md). |
| `tests/userspace/libc_string_test.py`, `tests/userspace/runtime_foundations_test.py`, `tests/userspace/runtime_stdio_test.py`, `tests/userspace/libm_accuracy_test.py`, `tests/userspace/libm_complex_accuracy_test.py`, `tests/userspace/libm_complex_probe.c`, `tests/userspace/tgmath_probe.c`, `tests/userspace/runtime_api_link_probe.c` and related probes | Host production-libc checks with private symbols: 49,716 bounded `strncat` cases and historical ASan control, string API references, strict header/ABI probes, independent format/conversion references, ASCII ctype, aligned allocation, allocator failure, errno, streams and termination callbacks. The original Mangrove math group checks 63,235 deterministic real results against MPFR and 27,689 complex results against MPC/MPFR, then repeats production sources under ASan/UBSan; type-generic dispatch plus unsupported-symbol, corrupted-result/quotient, per-family coverage and incomplete-record controls are included. A target-ABI executable links the implemented standard API surface against the actual libc and libm archives. The MPFR comparison requires x86-64 host execution and the MPFR and MPC shared libraries. Development-only; not a hosted C17 certification suite. | `make test-libc` (also in `make test`), `make test-math`. |
| `tools/mgfsck.c` | Independent, read-only host MGFS format, checksum, extent/allocation and namespace checker. Does not execute the runtime driver or repair media. | `make mgfsck`; run `build/mgfsck IMAGE`. |
| dosfstools, mtools, exfatprogs | External host `fsck.fat -n`, `mdir`/`mcopy`/`mtype`, `fsck.exfat -n`; independent formatting/extraction/checking. Not repository implementations or OS payloads. | Existing fixtures and guest runners. |
| `tools/mkmgfs.c`, `populate_mgfs.py`, `update_mgfs.py`, `copy_partition.py`, `image_payloads.py`; `tests/filesystems/mfqs/{images,mgfs_images}.py`, `tests/filesystems/exfat/exfat_names_image.py` | Host image construction/import/poisoning and independent Record/extent inspection. Provisioning support rather than runtime filesystem replacements. `guest_secondary_test.py` also contains the bounded read-only independent exFAT reader reused by guest runners. | `make mkmgfs`; invoked by existing image/qualification tools. |
| `tools/check_mgfs_version.py`, `generate_{exfat_upcase,fat32_uppercase}.py --check` | Host retained-image format admission and reproducibility/provenance checks for generated filename tables. Not complete filesystem checkers. | Existing image and namespace-test paths. |
| `tests/filesystems/fat32/fat_metadata_profile.py`, `tests/filesystems/mgfs/mgfs_stage_profile.py` | Optional host metadata-I/O, allocation and CPU measurements using temporary instrumented production sources and fixtures; support revision comparisons. | Direct Python invocation; see [FAT measurements](fat-metadata-performance.md) and [MGFS measurements](mgfs-traversal-performance.md). |
| `userspace/nettest/main.c`, `userspace/hello/main.c` | Opt-in native DNS/ICMP/UDP/TCP diagnostic and libc/allocator/anonymous-memory/syscall self-test application. Network testing requires real service/echo prerequisites; no automated general networking acceptance profile. | `make nettest hello`; manual guest use. |
| `tests/network/e1000_context_test.c`, `tests/network/e1000_tx_concurrency_test.c` | Production e1000 RX-context interleaving and multi-worker TX descriptor-ownership regressions. The spinlock implementation is a host adapter; these tests do not qualify hardware interrupts, DMA, teardown, or SMP device lifetime. | `make test-e1000`; included by `make test-net`. |
| `tests/network/tcp_stream_test.c` | Production TCP core with a deterministic peer: ACK-gated multi-segment send, retransmission, duplicate receive suppression, advertised-window updates, FIN/TIME_WAIT, reset, timeout, interruption and device-generation invalidation. The fixture verifies the protocol state machine, not wire interoperability or physical NIC behavior. | `make test-tcp`; included by `make test-net`. |
| `tests/network/icmp_state_test.c`, `tests/network/net_user_table_test.c` | ICMP request ownership and process-side echo admission, including sequence-scoped cancellation after timeout or device-generation loss so later requests can proceed. | `make test-net`. |
| `tests/network/ping_destination_test.c` | Production `ping` and libc network wrappers with a syscall adapter: numeric and DNS destinations (including digit-leading names), resolver failures, repeated attempts, and timeouts preserve destination bytes and handle cleanup. | `make test-net`. |
| `scripts/stress_kvm_boot.sh` | Specialist host KVM cold-boot probe of an existing USB image, retaining serial/framebuffer evidence. Uses its own image selection and boot interval; not native filesystem acceptance. | Explicit manual invocation only. |
| `scripts/physical_sandisk_test.sh`, `physical_sandisk_usbctl.sh` | Hardware-gated USB passthrough and narrowly identified physical-device bind/unbind helper. Requires separately authorized hardware and setup. | Never invoked by any MTS aggregate. |
| `scripts/update_dev_image.sh` and `tests/guest/dev_image_guard_test.py` | Normal image updater plus host guard regressions on disposable fixtures. The updater itself is not a test runner. | `make test-dev-tools`; normal image operations remain separate. |

Normal applications such as Reed, Shoot, device/volume services, `ping`,
`resolve`, `fetch`, `lsdsk`, `lsusb`, `diskutil`, `logv`, `time`, `mem` and `tmon` provide
real application/diagnostic surfaces. Guest tests exercise the ordinary
applications and services; MTS does not install alternative implementations.

The host groups remain `test-time`, `test-terminal`, `test-say`, `test-clipboard`, `test-reed`, `test-shoot`,
`test-mgfs-version`, `test-password`, `test-random`, `test-vmm`, `test-idt`, `test-pmm`, `test-heap`,
`test-net`, `test-fsstress`,
`test-history`, `test-mfqs`, `test-sync`, `test-storage`, `test-dev-tools` and
`test-mts`. `test-history` includes MGFS allocation/namespace/recovery and
history regressions. `test-sync` includes VFS/syscall/process lifetime,
anchored locations, checked reads/lookup, recovery inspection and locks. `test-storage`
includes FAT32/exFAT mutations, labels, ownership, identity, cache/GPT/format,
USB/BOT/xHCI/AHCI and removal interleavings. `test-launch` remains the older
compatibility alias for VMM, heap and history tests.

Fault injection is part of the existing fixtures and runners, not a separate
general engine. Host fixtures control write/flush/read/allocation failures,
torn metadata and specific thread interleavings; `host_barrier.h`,
`host_malloc_wrap.h` and `host_build.py` supply shared test support. Guest
lifetime/stress runners coordinate QEMU blkdebug and QMP with actual native
readiness and recovery-inspection witnesses. MFQS and fsstress are the seeded
randomized tools; malformed-media and historical controls remain in focused
tests and their respective oracles.

## Guest groups and evidence

The existing `tests/guest/guest_mgfs_test.py` supplies shared isolated boot, QMP,
framebuffer observation and native transcript primitives. Other runners reuse
it rather than installing another boot or filesystem path.
Its shared QMP client validates the greeting and capability negotiation,
matches command responses by request ID while retaining interleaved events,
and bounds each command with a monotonic deadline. Screenshot capture requires
a running guest, removes any prior image, and validates a newly written PPM;
protocol, state, and timeout failures fail the runner with the command name.
The root-MGFS runner accepts `--cpus 1|2|4` (default 1); requested CPUs are
checked against Pith's final online record. `--no-nic` omits the QEMU virtual NIC while
leaving the production kernel unchanged; it can isolate storage and scheduler
workloads from network-device behavior and does not qualify networking.
After shutdown the runner reads `/sys/logs/boot.log` from the guest image and
requires the requested number of CPUs in Pith's final online record. This
proves AP startup for that run, not concurrent heap stress or general SMP
correctness.

| Runner / existing Make target | Comprehensive selection |
| --- | --- |
| `guest_mgfs_test.py --power-history-smoke` / `test-guest-shutdown` | Three bounded two-vCPU boots over one disposable MGFS image: active-shell shutdown, QEMU guest-reset request for reboot, then in-guest history readback and clean shutdown. Each stopped image receives independent MGFS checking. This does not establish a same-process firmware reboot or physical power-loss recovery. |
| `guest_logout_test.py` / `test-guest-logout` | One two-vCPU manual-login workflow exercises repeated `exit`, empty-prompt Ctrl+D, and nonzero shell exit across sessions. It verifies that normal-screen Alt+PageUp can reveal a marker before session exit, that `clear` and Ctrl+L retain the vacated live page in scrollback, and that the oldest retained framebuffer view cannot reveal prior-session output after session reset. It also checks QMP captures contain only a fresh login prompt at each session boundary. The disposable guest is stopped after the visual checks; this mode does not qualify storage durability. The terminal host fixture verifies ring reset state and framebuffer rendering. |
| `guest_mgfs_test.py --network-ping-smoke` | A disposable two-vCPU Q35 guest verifies DHCP, then uses production `fstest network` to time out an echo to TEST-NET-3 and immediately receive a gateway echo on the same ICMP handle. It also checks 16 more echoes, the `ping` command, DNS, pathless `fetch http://example.com` through Shoot, and stopped-image MGFS integrity with the `make run` e1000 MAC. |
| `guest_mgfs_test.py` / `test-guest-mgfs` | Two root-MGFS create/second-boot verify/wrong-content campaigns; one additional relative-executable-launch campaign. |
| `guest_mgfs_test.py --random-smoke` / `test-guest-random` | One disposable two-vCPU boot exercises random readiness, a 2 MiB userspace request, four child-process requests, and independent stopped-image MGFS checking. This is API/runtime evidence, not entropy-source or cryptographic certification. |
| `guest_mgfs_test.py --thread-smoke` / `test-guest-threads` | Three fresh two-vCPU KVM boots and one four-vCPU boot exercise native Ring 3 workers in one process: simultaneous CPU execution, independent TLS/`errno`, atomics, mutexes and conditions, normal/explicit return, join/detach, repeated stack/TLS reclamation, blocked-worker process exit and worker-fault process termination. Each stopped image receives an independent MGFS check. This qualifies the native lifecycle and synchronization paths, not general loam thread safety or physical hardware. |
| `guest_scheduler_smp_test.py` / `test-guest-scheduler-smp` | Source-matched normal builds run 1-, 2-, and 4-vCPU KVM controls for no-migration at one CPU, same-thread migration on multicore, and timer preemption with oversubscribed spin-only workers, simultaneous CPU snapshots, and positive busy ticks on every online CPU. The opt-in `SCHEDULER_CONTENTION_GUEST_TEST=1` build additionally measures acquisitions and wait iterations on the global scheduler lock, first-run latency for HIGH/NORMAL/BACKGROUND cohorts, timed BACKGROUND wakeup promotion, worker completion/reaping, and repeated `scheduler_validate_state()` checks while the workload is active. The 2026-11-05 contention workload completed in about 5.5 seconds at each CPU count; NORMAL/BACKGROUND first ran at 4.999/5.498–5.499 seconds, and the wake worker returned after 749 ms. Scheduler-lock contention was 0 acquisitions at 1 vCPU, 8,931 at 2 vCPUs, and 78,035 at 4 vCPUs; multicore overlap samples were 763,635 and 1,613,980. The runner checks embedded Pith/workload hashes, child status, and independent MGFS integrity. Synthetic evidence controls reject missing scheduler, CPU, overlap, priority, wakeup, lifecycle, timeout, or queue-validation evidence. This is bounded QEMU KVM evidence, not a universal fairness bound, exhaustive race proof, or physical-hardware qualification. |
| `guest_device_smp_test.py` / `test-guest-device-smp` | Source-matched 2- and 4-vCPU KVM storage and e1000 workloads. Storage starts one native VFS/MGFS worker per CPU, writes and guest-reads exact 128 KiB files through the USB-backed root, samples process-wide multicore execution during active storage calls, then independently checks stopped-image file contents and MGFS integrity. Network keeps CPU workers active during an expected ICMP timeout and 16 verified QEMU-gateway replies; native before/after counters must advance and the post-run `/bin/netinfo` snapshot must report the expected packet counts. All runs require exact online/busy CPU masks, useful work, overlap samples, successful Shoot completion, and embedded Pith/fstest identity. Host negative controls reject missing CPUs, overlap, storage completion/readback, timeout distinction, replies or RX progress. Per-run source hashes and JSON are retained under the selected output path. This establishes bounded QEMU KVM concurrency; BOT command serialization remains, guest shutdown is not a power-loss test, and live e1000 removal/physical NIC behavior are outside this qualification. |
| `guest_slab_test.py` / `test-slab-guest`, `test-hybrid-guest`, and `test-vmm-range-guest` | Focused one-, two-, and four-vCPU KVM boots exercise allocator participation, cross-CPU frees, overlapping reclamation, remote-CR3 invalidation, all-online-CPU TLB acknowledgements, mapped-frame release refusal, and physical frame reuse after acknowledged teardown. Host evidence validators reject missing CPU participation, acknowledgements, or frame-lifetime witnesses; host simulated IPI tests do not replace guest SMP evidence. Each stopped guest image receives an independent MGFS check. |
| `guest_secondary_test.py` / `test-guest-secondary` | Two complete persistence/authority/read-only/negative-control campaigns per MGFS/FAT32/exFAT. |
| Same runner / `test-guest-hotplug` | Two MGFS idle campaigns plus wrong-replacement control; two retained-reference campaigns; two CWD/retained-reference campaigns per filesystem. |
| `guest_safe_test.py` / `test-guest-safe` | Two Reed/Shoot/native safe-file campaigns per filesystem, with read-only, wrong-content and replacement-flush controls. |
| `guest_safe_test.py --reed-no-conflict` / `test-guest-reed` | One two-vCPU MGFS application run on the production hybrid kernel; USB HID drives Shoot command completion, cursor insertion, long wrapped redirection, history draft restoration, command/path completion, output and Reed-file readback; Shoot launches a per-run Reed script, which exercises edit, undo, a Shift+U redo attempt, save, Save As and terminal restoration before shell exit and independent MGFS checking. The controller advances only on rendered state and fails with the current shell/editor stages after 25 seconds without progress. The integrated run reads saved text through Shoot but does not relaunch Reed on the copy. Native redo is PASS only when the rendered edit is observed; otherwise it is reported INCOMPLETE and the remaining workflow continues. Native stale-save conflict remains outside this mode. |
| `guest_lifetime_test.py` / direct CLI; replacement subset in `test-guest-safe` | MGFS online data/metadata-read errors, write/flush uncertainty and active-I/O removal feasibility; no-fault data/metadata-read/write/flush controls; replacement staging write/flush, publication, cleanup and missing-fault controls. Active-I/O removal requires QEMU's `simple` backend for the binary trace file and `log` backend for live text events, plus the `bdrv_co_pwritev_part`, `scsi_disk_new_request`, `scsi_disk_dma_command_WRITE`, `usb_msd_cmd_complete`, `usb_msd_cmd_cancel`, and `usb_port_detach` events. The runner observes the target SCSI write and USB detach before completion without relaxing the ordering assertion. See [QEMU tracing setup](qemu-trace.md) and the [QEMU tracing documentation](https://www.qemu.org/docs/master/devel/tracing.html). |
| `guest_stress_test.py` / `test-guest-stress` | All three filesystems, fixed zero plus generated recorded seed, 96 operations, two-boot persistence/replay, wrong-content controls and six additional MGFS model/status/prefix/incomplete/write/flush controls. |

Aggregate profiles invoke these existing Python runners directly after one
shared isolated build, avoiding repeated forced builds. Individual Make targets
retain their campaign defaults. Their output variables default empty, so guest
images use temporary workspaces; setting a matching `*_OUTPUT` variable keeps
the caller-selected output tree.
Comprehensive selection is explicit in `tests/guest/mts.py`; standard guest selection
does not silently include the comprehensive-only rows.

Runners require actual native child completion and operation/status/identity
evidence. Only after QEMU has exited do they extract media and use independent
MGFS checking/Record decoding, FAT32 checking/mtools, or exFAT checking/bounded
stream decoding. Unsupported reader layouts fail qualification. Confirmed
secondary unmount and persisted cold-boot readback are distinct from system
shutdown. The production poweroff/reboot path requests bounded application and
leaf-service cleanup, then synchronizes mounted filesystems before the ACPI
transition. These guest campaigns do not exercise those power transitions or
establish hardware power-loss recovery. Lifetime runs that report unresolved
media uncertainty explicitly preserve that selected image without automatic
repair or reboot recovery.

The October 22 integrated run exposed a scheduler ownership race before
preemption, now covered by `scheduler_current_test.py`; the technical record
is [Issue #1](https://github.com/oyer0/mangrove/issues/1). On corrected source,
the production-default two-vCPU TCG create/verify/read-only workflow completed
with child status zero and clean independent MGFS checks in every phase. An
indexed-only one-vCPU campaign also completed create, verify, stdio, time and
math phases. See [application qualification](guest-safe-files.md) for exact
interactive witnesses and the preserved interrupted-write observation. The
full interactive report remains INCOMPLETE for unobserved native Reed redo;
stale-save conflict still requires a supported coordination channel. These
results do not establish complete interactive qualification or physical-hardware
behavior.

## Reporting, failures and bounds

Each aggregate writes `summary.json`, one `<group>.log`, and existing runner
evidence directories below its owned output while running. The summary records profile,
revision/working-tree provenance, command, whether it actually started,
duration, return code, result/reason
and report path. It is published before execution and atomically updated after
each group, so missing final completion remains INCOMPLETE. Existing runner
reports, native transcripts, traces, checkers, screenshots and media remain the
authoritative detailed evidence while the run is active. MTS checks zero command exit and the requested
runner report status, campaign count/backend membership and completed phases;
it delegates syscall/content/oracle validation to those unmodified runners.

- **PASS**: all required profile groups completed. Guest command exit alone or
  a printed PASS does not suffice without a well-formed existing runner report.
- **FAIL**: an executed command/test failed. A predeclared lifetime negative
  control may have runner status EXPECTED_FAILURE only after its own precise
  assertions pass and its command exits zero; MTS records that original status.
- **SKIPPED**: a group is explicitly outside the selected profile, manual or
  hardware-gated. The summary states why. Optional exclusions do not qualify
  their capabilities and do not invalidate the selected profile.
- **INCOMPLETE**: required work lacked prerequisites, capacity, time,
  completion evidence or was interrupted. A required skip cannot become PASS.

The Python aggregate exits 0 for PASS, 1 for FAIL and 2 for INCOMPLETE. GNU
Make maps a failed recipe to its own nonzero exit; use the printed final
summary to distinguish failure from incomplete qualification. A temporary
MTS output is removed after its result is recorded to stdout. On failure,
bounded reports and concise logs are copied to a unique `build/test-failures`
directory; generated images are discarded unless a runner marks their exact
contents as necessary.

Required missing-tool/skip notices in host logs also prevent aggregate PASS.
MFQS's existing `INCOMPLETE broader qualification:` line describes future
coverage outside its supported host profile; it is retained as a limitation,
not mistaken for a missing required backend. Actual missing MFQS backend
evidence remains INCOMPLETE. Assertions and sanitizer failures remain failures.

MTS continues independent groups after ordinary failures. A failed guest build
prevents dependent guest execution; interruption prevents starting further
required work. Deadlines are 30 minutes per ordinary host group, 60 minutes for
MFQS/storage, two hours for the Windows heap-profile history group, 15 minutes
for the build and two hours per guest group. Existing shorter per-boot/native
deadlines still apply. A monitored 64 MiB group-log
limit stops excessive output; a producer can emit beyond it between checks,
and oversized logs never qualify. Handled deadlines and interruptions terminate
and reap owned QEMU process sessions before cleanup. Independent post-run image
checks complete before a successful image is removed. SIGKILL or host failure
may prevent cleanup; confirm no owned QEMU process remains before inspecting
media and treat such a run as incomplete. Explicit output paths are never
pruned. Pass `--retain-artifacts` or `MTS_RETAIN_ARTIFACTS=1` to keep complete
generated artifacts for debugging. Default failed runs keep bounded diagnostic
bundles in `build/test-failures` (at most 12 owned bundles and 1 GiB total);
each bundle limits copied logs/reports to 32 MiB and may retain at most two
explicitly selected media files, capped at 256 MiB total. Older bundles are
pruned only when they carry the runner's ownership marker. Opt-in retained
workspaces and caller-selected output directories are not rotated or pruned.

ASan leak detection defaults to disabled (`detect_leaks=0`) unless the caller
explicitly supplies `ASAN_OPTIONS`; the summary records the value. Host
controlled dependencies, single-vCPU QEMU evidence, real hardware, SMP, macOS,
power-loss durability, persistent repair, Unicode/large-volume scaling and
exhaustive concurrent/fault schedules remain separate evidence boundaries.
An MTS PASS is scoped to the selected profile and these documented contracts.
