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

Install Git for Windows, MSYS2, native x86-64 QEMU, and 7-Zip with WinGet
from PowerShell. Git for Windows supplies GNU `diff` and `cmp`, which the
repository-local exfatprogs build uses. 7-Zip extracts the tested sanitizer
compiler archive. Open a new PowerShell window after installation so the
updated command search path is visible.

```powershell
winget install --id Git.Git --exact
winget install --id MSYS2.MSYS2 --exact
winget install --id SoftwareFreedomConservancy.QEMU --exact
winget install --id 7zip.7zip --exact
```

Open the MSYS2 UCRT64 shell. Update MSYS2 first. If the update asks you to
close the shell, do so, open UCRT64 again, and repeat the update command before
installing the packages below.

```sh
pacman -Syu
pacman -S --needed make gcc dosfstools \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-binutils \
  mingw-w64-ucrt-x86_64-python \
  mingw-w64-ucrt-x86_64-mtools \
  mingw-w64-ucrt-x86_64-mpfr \
  mingw-w64-ucrt-x86_64-mpc
```

GNU Make, MSYS2 GCC and `dosfstools` support repository builds and FAT image
checks. UCRT64 GCC/binutils provide the native Windows UEFI compiler and
linker. UCRT64 Python and mtools support image and qualification scripts;
MPFR and MPC provide the independent math-test oracle libraries. The separate
MSYS GCC builds the repository-local exfatprogs tools. The comprehensive MTS
profile also needs native Windows QEMU with WHPX, Simple and log trace
backends, and the required events; the WinGet package path is checked below. No Linux KVM, Linux
device tools, cloud service or physical disk is used by this workflow.

The build-only minimum is Git, MSYS2 Make/GCC/binutils/Python, UCRT64
MinGW-w64 GCC/binutils, and a compatible x86-64 ELF GCC/binutils toolchain.
The full host MTS profile additionally uses native ASan/UBSan GCC, MPFR/MPC,
FAT tools, mtools, and the local exfatprogs tools. Guest qualification adds
QEMU, bundled OVMF, WHPX, and QEMU's required trace backends/events. The single
package command above installs the complete set for convenience.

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

Download and unpack it into the ignored repository-local toolchain directory
from PowerShell:

```powershell
New-Item -ItemType Directory -Force build | Out-Null
New-Item -ItemType Directory -Force build/toolchains/x86_64-elf | Out-Null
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

### Host-test sanitizer compiler

MSYS2's UCRT64 GCC does not provide the ASan and UBSan runtime archives used
by the host regression suite. A tested native x86-64 MinGW GCC 14.4 build is
available as `gcc-14.4.0-ssbssa-1-x86_64.7z`, SHA-256
`2457FD96378BAD6931F517C5541B160A7C00425508F7E94E58C7FF2306CAD679`.
Download and extract it locally; the hash is checked before extraction:

```powershell
New-Item -ItemType Directory -Force build | Out-Null
$archive = 'build/gcc-14.4.0-ssbssa-1-x86_64.7z'
Invoke-WebRequest `
  'https://github.com/ssbssa/gcc/releases/download/gcc-14.4-ssbssa-1/gcc-14.4.0-ssbssa-1-x86_64.7z' `
  -OutFile $archive
if ((Get-FileHash $archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne `
  '2457fd96378bad6931f517c5541b160a7c00425508f7e94e58c7ff2306cad679') {
  throw 'Sanitizer GCC archive checksum mismatch'
}
7z.exe x $archive '-obuild/gcc-san' -y
$sanitizerGcc = Get-ChildItem build/gcc-san -Filter gcc.exe -File -Recurse |
  Where-Object { $_.Directory.Name -eq 'bin' } |
  Select-Object -First 1
if (-not $sanitizerGcc) { throw 'The archive did not contain bin/gcc.exe' }
$sanitizerGcc.FullName
```

The archive and GCC release are hosted by the GCC distributor linked in the
release index: <https://github.com/ssbssa/gcc/releases>. This compiler is a
tested setup option, not a pinned build dependency: another native
`x86_64-w64-mingw32` GCC is acceptable when it passes the repository's real
ASan and UBSan compile/run controls. `-fsanitize=leak` is not supported by
this tested Windows toolchain; Windows MTS uses ASan and UBSan, with explicit
allocation/reclamation assertions where applicable.

## Repository-local tools and offline operation

Clone the full repository once. Several filesystem negative controls compile
known earlier revisions from the local Git object database, so a shallow
clone is not sufficient:

```powershell
git clone https://github.com/oyer0/mangrove.git
Set-Location mangrove
```

The exFAT host regressions require independent `mkfs.exfat` and `fsck.exfat`
tools. Build upstream exfatprogs 1.4.5 with the supplied reproducible script;
it verifies the archive checksum and puts the two executables in ignored
`build/windows-exfat/bin`:

```powershell
$msys2 = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' }
powershell.exe -NoProfile -ExecutionPolicy Bypass -File `
  .\tools\build_windows_exfatprogs.ps1 -Msys2Root $msys2
```

The script downloads source during setup if it is not already cached in
`build/`. After tool installation and repository setup, builds, image
creation, host tests, and guest qualification run from the local checkout and
do not require network access. Keep the GCC archive and verified exfatprogs
source archive in `build/` if you want to reproduce setup without downloading
them again.

## Local configuration and commands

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
its target and executes ASan and UBSan clean and faulting controls. Set it to
the path printed by the sanitizer archive extraction above, or pass that path
with `-SanitizerGcc` to the PowerShell entry point.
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
$env:MSYS2_ROOT = $msys2
$env:MANGROVE_SANITIZER_CC = $sanitizerGcc.FullName
$env:MANGROVE_EXFAT_TOOLS_BIN = (Resolve-Path build/windows-exfat/bin).Path
$env:PATH = "$(Resolve-Path build/toolchains/x86_64-elf/bin);$(Resolve-Path build/windows-exfat/bin);$env:MSYS2_ROOT\ucrt64\bin;$env:MSYS2_ROOT\usr\bin;$env:PATH"
& (Join-Path $env:MSYS2_ROOT 'usr\bin\make.exe') test
```

The MSYS2 shell equivalent is to set `MSYS2_ROOT`, optionally select
`MANGROVE_SANITIZER_CC`, and add the compiler and `build/windows-exfat/bin`
directories to the process `PATH`, then run `make test`. Build-only Make goals
do not run sanitizer discovery.

If PowerShell's execution policy blocks local scripts, use a process-only
policy override; this does not change the user or machine policy. Run these
from PowerShell in the repository root:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task image
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task test
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task guest
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1 -Task run
```

The build and image tasks use GNU Make. To pass Make variables, use an array
so each Make assignment is a separate argument:

```powershell
& .\build-windows.ps1 -Task run -MakeArgument @('QEMU_ACCEL=whpx')
```

`-Task image` creates or updates the persistent development disk. Use
`-Task fresh-image` to explicitly reset it. For a build directory that can be
cleaned independently, pass `-MakeArgument 'BUILD_DIR=build/windows-output'`
to both the build and clean tasks. Make refuses to clean a directory containing
the documented local Windows configuration, toolchains, or firmware.

### Verify the complete environment

Run these checks after configuring the local ELF and sanitizer toolchains and
building exfatprogs:

```powershell
$msys2 = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' }
$env:MSYS2_ROOT = $msys2
$qemu = Join-Path $env:ProgramFiles 'qemu\qemu-system-x86_64.exe'
if (-not (Test-Path $qemu)) {
  $qemu = (Get-Command qemu-system-x86_64.exe -ErrorAction Stop).Source
}
$env:PATH = "$(Split-Path $qemu);$msys2\ucrt64\bin;$msys2\usr\bin;$(Resolve-Path build/windows-exfat/bin);$env:PATH"
$sanitizerGcc = Get-ChildItem build/gcc-san -Filter gcc.exe -File -Recurse |
  Where-Object { $_.Directory.Name -eq 'bin' } |
  Select-Object -First 1
if (-not $sanitizerGcc) { throw 'The sanitizer GCC was not found under build/gcc-san' }
$env:MANGROVE_SANITIZER_CC = $sanitizerGcc.FullName
$code = python tests/guest/ovmf_firmware.py --kind code
$vars = python tests/guest/ovmf_firmware.py --kind vars
if (-not (Test-Path $code) -or -not (Test-Path $vars)) { throw 'OVMF discovery failed' }
& $qemu -accel help
python tests/guest/qemu_accel.py --qemu $qemu --accel whpx
python tools/check_qemu_trace.py --qemu $qemu
python tests/toolchain/windows_sanitizer_cc.py
Get-Command make, python, python3, mkfs.fat, fsck.fat, mdir, mcopy, mkfs.exfat, fsck.exfat
& (Join-Path $msys2 'ucrt64\bin\x86_64-w64-mingw32-gcc.exe') --version
& (Join-Path $msys2 'ucrt64\bin\x86_64-w64-mingw32-ld.exe') -V
& $sanitizerGcc.FullName -dumpmachine
& (Get-ChildItem build/toolchains/x86_64-elf -Filter '*-gcc.exe' -File -Recurse |
  Select-Object -First 1).FullName -dumpmachine
```

The WinGet package normally installs at `$env:ProgramFiles\qemu`; the wrapper
checks that location and then PATH. Set `QemuBin` in
`build/windows.local.psd1` or `MANGROVE_QEMU_BIN` if it is elsewhere. The
trace preflight verifies the six storage/USB trace events and confirms that
the binary trace-file option works. It starts a diskless `-machine none` QEMU
instance. The Windows QEMU package must pass this check; if it does not, the
[trace-capable QEMU guide](qemu-trace.md) documents the reproducible upstream
source build for Linux, macOS, and Windows. The Windows source-build fallback
has not been executed as part of Mangrove's Windows qualification.

For QEMU acceleration, install the Windows Hypervisor Platform feature from
an elevated PowerShell when it is not enabled, then restart if requested:

```powershell
Enable-WindowsOptionalFeature -Online -FeatureName HypervisorPlatform -All
```

Hardware virtualization must also be enabled in firmware. The helper above
fails with a diagnostic if WHPX is unavailable. Windows defaults to WHPX;
TCG is an explicit emulation choice with `MTS_ACCEL=tcg`. Linux requires KVM
and does not silently fall back; macOS uses its documented HVF/TCG path.

## Build and qualification workflows

Build and image commands use the PowerShell wrapper so the matching MSYS2,
ELF, UEFI, QEMU, and repository-local tool paths are selected for the process:

```powershell
& .\build-windows.ps1 -Task build
& .\build-windows.ps1 -Task image
& .\build-windows.ps1 -Task run -MakeArgument @('QEMU_ACCEL=whpx')
& .\build-windows.ps1 -Task test -SanitizerGcc $sanitizerGcc.FullName
```

`build` forces the target binaries rebuild. `image` updates the persistent
development image under `.mangrove/`; `fresh-image` intentionally resets that
image. `usb-image` creates a regular image file under `build/`. Image
commands do not access physical storage devices.

To repeat the complete host and comprehensive guest qualification after the
ordinary setup, run the forced build, all host MTS groups, and the
comprehensive guest matrix. Give the guest run a new output directory on the
checkout volume:

```powershell
& .\build-windows.ps1 -Task build
& .\build-windows.ps1 -Task test -SanitizerGcc $sanitizerGcc.FullName
& .\build-windows.ps1 -Task guest -MakeArgument @(
  'MTS_COMPREHENSIVE=1'
  'MTS_ACCEL=whpx'
  'MTS_OUTPUT=build/mts-windows-whpx'
)
```

The standard `guest` command omits `MTS_COMPREHENSIVE=1`. The comprehensive
matrix requires 64 GiB free for disposable virtual disks and evidence; the
host profile requires 8 GiB. The guest build and test artifacts remain under
the selected output path. The direct Make equivalent is `make test-all` from
MSYS2 UCRT64 with the configured toolchain and QEMU on PATH.

The imported Windows portability work previously passed all 23 required
Windows host MTS groups and all 23 comprehensive WHPX guest groups against
its unchanged source snapshot. That retained result is prior evidence; this
guide documents reproducible commands and does not claim a new Windows
qualification run.

## OVMF firmware

The tested WinGet QEMU package includes x64 firmware at
`share/edk2-x86_64-code.fd` and `share/edk2-i386-vars.fd`; the firmware
discovery helper checks the QEMU installation automatically. Use a matching
CODE and VARS pair if selecting another QEMU distribution, and pass explicit
`OVMF_CODE_SOURCE` and `OVMF_VARS_SOURCE` Make variables when needed. The
Makefile copies the variable store to a disposable build copy before boot.

## Images and tests

The EFI FAT image uses `mkfs.fat` and mtools. GPT metadata is written and
verified by the repository's Python image utility. For optional independent
GPT inspection, install `mingw-w64-ucrt-x86_64-gptfdisk` in MSYS2:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gptfdisk
```

Then run `sgdisk -v MangroveDev.img` from the image directory. No physical
disk or removable device is used by these commands. `make fresh-image` creates the
persistent virtual development disk under `.mangrove/`. `make usb-image`
creates a regular file under `build/`; do not pass physical device paths to
any image or flashing utility.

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
