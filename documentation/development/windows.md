# Windows development setup

The Windows workflow uses PowerShell for Git and project commands, MSYS2
UCRT64 for host tools, a Windows-hosted GNU GCC cross compiler and GNU
Binutils for Mangrove's x86-64 ELF targets, and MinGW-w64 GCC/binutils for the
UEFI PE/COFF loader. The ELF compiler must emit ELF64 x86-64 objects, support
Mangrove's freestanding build flags and native local-exec TLS, and link with
the repository's scripts without adding host runtime dependencies. The build
entry point probes the target object format and the `_Thread_local` source
used by libc `errno` before invoking Make. `x86_64-elf` is the default
compiler prefix; compatible prefixes such as `x86_64-linux-gnu` can be set
locally and are validated by capability.

## Install host tools

Install Git, MSYS2, and native QEMU with WinGet from PowerShell:

```powershell
winget install --id Git.Git --exact
winget install --id MSYS2.MSYS2 --exact
winget install --id SoftwareFreedomConservancy.QEMU --exact
```

Open the MSYS2 UCRT64 shell once, then install GNU Make, UCRT64 GCC/binutils,
Python, and FAT/GPT utilities. The separate MSYS `gcc` package builds the
exfatprogs host utilities.

```sh
pacman -Syu
pacman -S --needed make gcc dosfstools \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-binutils \
  mingw-w64-ucrt-x86_64-python \
  mingw-w64-ucrt-x86_64-mtools \
  mingw-w64-ucrt-x86_64-mpfr \
  mingw-w64-ucrt-x86_64-mpc
```

Mangrove's UEFI build requires the UCRT64 `x86_64-w64-mingw32-gcc` and GNU
`ld.exe` from the same UCRT64 binutils package. The compiler targets Windows
PE/COFF and the linker advertises the `i386pep` and `i386pe` emulations. Its
kernel and userspace require a distinct compiler whose `-dumpmachine` is
an x86-64 ELF target. The compiler must support freestanding GNU C, GNU-compatible
assembler options, static TLS with the `local-exec` model, and produce ELF64
x86-64 files. The corresponding GNU linker, `ar`, `objcopy`, `nm`, and
`readelf` must handle ELF. A Linux-targeted compiler is only compatible if it
also works freestanding with Mangrove’s linker script and adds no Linux
runtime dependencies. `build-windows.ps1` checks the target and probes the
TLS relocation; it does not require a specific vendor or version.

### Tested GCC distribution

The [OSDev-listed GCC 15.2 Windows x86_64-elf release](https://github.com/lordmilko/i686-elf-tools/releases/tag/15.2.0)
was tested with a clean Mangrove binaries build. Archive:
`x86_64-elf-tools-windows.zip`.

SHA-256:
`6aec054801ef368f1607c8e1ad5c61f5fef975035ee23a890b7cb71ca6987933`

Download and unpack it into `build/toolchains/x86_64-elf` from PowerShell:

```powershell
New-Item -ItemType Directory -Force build | Out-Null
$archive = 'build/x86_64-elf-tools-windows.zip'
Invoke-WebRequest `
  'https://github.com/lordmilko/i686-elf-tools/releases/download/15.2.0/x86_64-elf-tools-windows.zip' `
  -OutFile $archive
if ((Get-FileHash $archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne `
  '6aec054801ef368f1607c8e1ad5c61f5fef975035ee23a890b7cb71ca6987933') {
  throw 'GCC archive checksum mismatch'
}
Expand-Archive -LiteralPath $archive -DestinationPath build/toolchains/x86_64-elf
```

The release is a recommended tested option, not a required vendor or version.
For another compatible GCC, set its `bin` directory as `ElfToolchainBin` and
its command prefix as `ElfToolPrefix` in `build/windows.local.psd1`, or use the
`MANGROVE_ELF_TOOLCHAIN_BIN` and `MANGROVE_ELF_TOOL_PREFIX` environment
variables. The build checks the x86-64 target, ELF64 format and native TLS
relocation support. A complete build then checks whether its linker,
assembler and helper tools work with Mangrove's flags.

## Local configuration and commands

In an empty checkout directory, run `git clone https://github.com/oyer0/mangrove.git .`
from PowerShell. Use a full clone, since several filesystem negative controls
compile code from specific published revisions. Builds and the standard and
comprehensive MTS profiles use installed tools and local source after setup.

Copy the tracked example into the ignored local configuration:

```powershell
if (-not (Test-Path -LiteralPath build/windows.local.psd1)) {
  New-Item -ItemType Directory -Force build | Out-Null
  Copy-Item documentation/development/windows.local.example.psd1 `
    build/windows.local.psd1
}
```

Set `Msys2Root` if MSYS2 is not available via `MSYS2_ROOT`. The file is local
and ignored by Git. Set `ElfToolchainBin` to
another compiler’s `bin` folder when needed. The entry point prepends these
directories for the build and restores the caller's environment and working
directory when it exits. `QemuBin` can select a native Windows QEMU installation.
When blank, the entry point checks the standard WinGet location and then PATH.

`SanitizerGcc` selects the native Windows GCC used for host tests. Make checks
its target and executes ASan and UBSan clean and faulting controls.
`ExfatToolsBin` defaults to
`build/windows-exfat/bin`, the output directory of the exfatprogs build
script. The selected path is added to this PowerShell process's PATH.

For direct Make invocation, the Windows `test%` targets search the configured
compiler, repository-local `build/toolchains/*/bin` and `toolchains/*/bin`,
then PATH. Each candidate must target native x86-64 MinGW and pass the same
ASan/UBSan positive and negative controls. Set `MANGROVE_SANITIZER_CC` only
when you want to select a specific compatible GCC. For example, from
PowerShell:

```powershell
$env:MSYS2_ROOT = 'C:\msys64'
$env:MANGROVE_SANITIZER_CC = (Resolve-Path build/gcc-san/bin/gcc.exe).Path
$env:MANGROVE_EXFAT_TOOLS_BIN = (Resolve-Path build/windows-exfat/bin).Path
$env:PATH = "$(Resolve-Path build/toolchains/x86_64-elf/bin);$env:MSYS2_ROOT\ucrt64\bin;$env:MSYS2_ROOT\usr\bin;$env:PATH"
& (Join-Path $env:MSYS2_ROOT 'usr\bin\make.exe') test
```

The MSYS2 shell equivalent is to set `MSYS2_ROOT`, optionally select
`MANGROVE_SANITIZER_CC`, and add the compiler and `build/windows-exfat/bin`
directories to the process `PATH`, then run `make test`. Build-only Make goals
do not run sanitizer discovery.

If PowerShell's execution policy blocks local scripts, use a process-only
policy override; this does not change the user or machine policy:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task image
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task test
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task guest
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task run
```

The build and image tasks use GNU Make. To pass Make variables, append them:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 `
  -Task run -MakeArgument 'QEMU_ACCEL=whpx'
```

`-Task image` creates or updates the persistent development disk. Use
`-Task fresh-image` to explicitly reset it. For a build directory that can be
cleaned independently, pass `-MakeArgument 'BUILD_DIR=build/windows-output'`
to both the build and clean tasks. Make refuses to clean a directory containing
the documented local Windows configuration, toolchains, or firmware.

Linux guest automation requires KVM by default and reports an actionable error
when KVM is unavailable; select TCG explicitly for emulation. Windows prefers
WHPX, and supported Intel macOS hosts prefer HVF, with TCG as the default when
those accelerators are unavailable. An unavailable explicitly requested
accelerator is an error and never falls back silently.
QEMU 11.1.0 with its bundled UEFI firmware passed the WHPX root filesystem
campaign with two guest CPUs online. Select WHPX explicitly or request TCG
with `MTS_ACCEL=whpx` or `MTS_ACCEL=tcg`. The standard guest campaign runs
the root and secondary filesystem profiles. To run the comprehensive guest
matrix with hotplug, filesystem fault controls, and stress, use:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command `
  '& .\build-windows.ps1 -Task guest -MakeArgument MTS_ACCEL=whpx,MTS_COMPREHENSIVE=1,MTS_OUTPUT=build/mts-whpx'
```

The comprehensive guest matrix requires 64 GiB free for disposable virtual
disks and evidence. Choose a new output directory on the checkout volume for
each run. The isolated guest build lives under that directory and Make needs
a relative path from the checkout. Without `MTS_OUTPUT`, any configured
`TMPDIR` must also resolve to the checkout volume for guest runs.

WHPX requires the Windows Hypervisor Platform optional feature and hardware
virtualization enabled in the machine firmware. Enable the Windows feature
from Windows Features or an elevated PowerShell session and restart if Windows
requests it. The development scripts do not alter Windows features or firmware
settings.

## OVMF firmware

The tested WinGet QEMU package includes x64 firmware at `share/edk2-x86_64-code.fd`
and `share/edk2-i386-vars.fd`; the firmware discovery helper checks the QEMU
installation automatically. If using a QEMU build without bundled OVMF,
download compatible x64 CODE and VARS images from the
[EDK2 nightly binary index](https://retrage.github.io/edk2-nightly/) into
`build/firmware` as `OVMF_CODE.fd` and `OVMF_VARS.fd`. Firmware paths can also
be supplied explicitly through `OVMF_CODE_SOURCE` and `OVMF_VARS_SOURCE`.
The Makefile copies the variable store to a disposable build copy before boot.

## Images and tests

The EFI FAT image uses `mkfs.fat` and mtools. GPT metadata is written and
verified by the repository's Python image utility. For independent GPT
inspection, install `mingw-w64-ucrt-x86_64-gptfdisk` with `pacman` and run
`sgdisk -v MangroveDev.img` from the image directory. No physical disk or
removable device is used by these commands. `make fresh-image` creates the persistent virtual development disk
under `.mangrove/`. `make usb-image` creates a regular file under `build/`;
do not pass physical device paths to any image or flashing utility.

`make test` runs host regression tests. MSYS2 UCRT64 GCC 16.2 lacks
`libasan` and `libubsan`. The tested sanitizer-capable GCC 14.4 targets
`x86_64-w64-mingw32`, uses the `mcf` thread model, and ships both runtime
archives. Host fixtures use shared Win32 adapters for locks, condition variables,
barriers, and threads. All 23 required MTS host groups have passed on Windows,
including the sanitizer-backed slab, heap, and filesystem regressions.

PowerShell, direct Make, and MTS use the same process-local policy to capture
crash diagnostics and exact exit statuses without Windows error dialogs.
The policy applies to tests and their children and leaves Windows-wide error
reporting settings alone.

The tested GCC 14.4 archive is optional, not required by the build. Archive:
`gcc-14.4.0-ssbssa-1-x86_64.7z`; SHA-256:
`2457FD96378BAD6931F517C5541B160A7C00425508F7E94E58C7FF2306CAD679`.
Its release page is <https://github.com/ssbssa/gcc/releases>. Extract it to a
local directory and set `SanitizerGcc` in `build/windows.local.psd1` or
`MANGROVE_SANITIZER_CC` to its `bin\gcc.exe`. Other GCC builds may be supplied;
the entry point checks their target and executes positive and negative
sanitizer controls. Validation is capability based and does not require a
specific vendor or version.

Windows host sanitizer coverage uses GCC AddressSanitizer and
UndefinedBehaviorSanitizer instrumentation. The probe verifies heap, stack,
and global buffer overflows, use-after-free, signed overflow, invalid shifts,
and division by zero. On the tested Windows GCC, `-fsanitize=leak` fails to
link with `cannot find -llsan`. Enabling `ASAN_OPTIONS=detect_leaks=1` also
exits with an unsupported-platform diagnostic on both a clean program and an
intentionally leaking one. MTS defaults to `ASAN_OPTIONS=detect_leaks=0`.
Native Windows LeakSanitizer coverage remains unavailable. Explicit allocation
and reclamation assertions still run.

Dr. Memory 2.6.20434 was evaluated as an independent leak checker for
native GNU-built executables. On Windows 11 build 26300 it failed before a
clean allocation/free control entered `main` and produced no leak report.
[Upstream Windows startup failures](https://github.com/DynamoRIO/drmemory/issues/2573)

A native Boehm GC 8.2.12 evaluation detected unreachable collector-managed
objects and preserved live objects reachable from globals, registered thread
stacks, and registers. It falsely reported live objects referenced only through
GCC or Win32 thread-local storage, and missed intentionally leaked `HeapAlloc`
memory. These limits leave Windows without equivalent reachability-based leak
coverage. Boehm GC is outside the build and test dependencies.

The MGFS checker-record regression has a Windows host-media implementation
using Windows file APIs. It opens only bounded regular disk files, rejects
reparse points and device/UNC namespaces, and preserves the shared test's
read-only checker assertions and corruption cases. All 23 cases passed with
ASan and UBSan enabled; the MGFS formatter uses the MSYS2 compiler because its
implementation needs POSIX image-file calls. ELF GCC checks the target's
LP64 declarations. Windows host fixtures exercise the same 64-bit time and
file position semantics, including stdio seeks above 4 GiB, and Mangrove's
signed 32-bit `wchar_t`.

The deterministic Reed input trace analyzer tests run on Windows. Live capture
of physical keyboard events remains Linux-only because it reads Linux evdev
devices. On Windows, the live capture entry point reports the missing evdev
backend explicitly and does not open host devices.

The manual `scripts/stress_kvm_boot.sh` capture utility requires Linux
`/dev/kvm` access and a Unix monitor socket. MTS guest qualification uses
QMP over subprocess pipes for Windows boot and diagnostic capture.

The exFAT host regression requires independent `mkfs.exfat` and `fsck.exfat`
verification. `tools/build_windows_exfatprogs.ps1 -Msys2Root <MSYS2 root>`
builds upstream exfatprogs 1.4.5 with MSYS2 GCC and GNU Make, verifies its
source archive checksum, and installs the two tools under ignored `build/`.
For the default MSYS2 installation, run from PowerShell:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\build_windows_exfatprogs.ps1 -Msys2Root C:\msys64
```

The compatibility shim covers only Linux block-device declarations unused
for regular image files. GNU diff and cmp from the standard Git for Windows
installation are used by upstream configure. The Windows MFQS exFAT
profile finds the default `build/windows-exfat/bin` output automatically.
Direct Make users can set `MANGROVE_EXFAT_TOOLS_BIN` or add the directory to
their process PATH. The Windows MFQS run passed the fixed and generated
profiles with ASan and UBSan and independent exFAT checks. The separate
storage tests exercise imported Unicode and SYSTEM entries, final-cluster
boundaries and overflow, formatting and mutation failures, and large files.
These tests use regular virtual images and simulated block I/O.

The [optional FAT metadata profiler](fat-metadata-performance.md) runs on
Windows. Its write-budget mode retains the 12,500-write ceiling on the
original exFAT workloads. The doubly fragmented 2 MiB old/new replacement
uses a per-sector budget derived from its fixed fixture layout and verifies
the complete persisted payload and ownership. It recorded 16,453 writes.
