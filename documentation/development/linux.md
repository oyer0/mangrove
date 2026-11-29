# Linux development setup

Linux is Mangrove's fully supported and recommended development and testing
host. This guide covers Fedora and Debian/Ubuntu package families. Use an
x86-64 host for the complete MTS profile: its MPFR math oracle executes x86-64
host binaries.

After the operating-system packages are installed and the repository is
available locally, builds and qualification use the checked-out sources and
local tools. They do not require cloud services or network access. Package
installation and the initial repository checkout do require access to their
configured package/repository sources.

## Check out the repository

Use a full Git clone because some host regressions compile production sources
from earlier repository revisions. If the checkout is already available,
continue from its root:

```sh
git clone https://github.com/oyer0/mangrove.git
cd mangrove
```

After the clone and dependency setup, the build and qualification procedures
below work offline.

## Install the ordinary build toolchain

These packages build the UEFI loader, Pith, userspace, libraries, and images.
GCC and GNU Binutils are required; Mangrove does not use Clang or LLVM for
these builds. The host GCC must support GNU C17, freestanding x86-64 output,
and GNU assembly/linker options. MinGW-w64 GCC and Binutils provide the
PE/COFF UEFI toolchain.

### Fedora

```sh
sudo dnf install \
  git gcc binutils make \
  mingw64-gcc mingw64-binutils \
  python3 dosfstools mtools
```

### Debian or Ubuntu

```sh
sudo apt-get update
sudo apt-get install \
  git build-essential binutils \
  gcc-mingw-w64-x86-64 binutils-mingw-w64-x86-64 \
  python3 dosfstools mtools
```

`build-essential` supplies GNU make and native GCC on Debian/Ubuntu. Python's
standard library is sufficient for Mangrove's image and test scripts. The
image tools create GPT metadata without a separate partitioning utility.

## Add the complete host and guest qualification tools

The host profile also needs ASan and UBSan from GCC, MPFR and MPC shared
libraries for the independent math oracle, and exfatprogs for independent
exFAT image creation/checking. GCC packages above include their sanitizer
runtimes. The guest profiles need x86-64 QEMU, OVMF firmware, and KVM access.
FAT and exFAT utilities remain host-side tools: qualification opens only
disposable regular image files, never physical storage devices.

### Fedora

```sh
sudo dnf install \
  mpfr-devel libmpc-devel exfatprogs \
  qemu-kvm qemu-system-x86 edk2-ovmf \
  socat psmisc lsof
```

### Debian or Ubuntu

```sh
sudo apt-get install \
  libmpfr-dev libmpc-dev exfatprogs \
  qemu-system-x86 ovmf \
  socat psmisc lsof
```

`socat`, `psmisc`, and `lsof` support optional monitor/capture and persistent
image-in-use diagnostics; `gdisk` is optional for independent GPT inspection.
Install it with `sudo dnf install gdisk` or `sudo apt-get install gdisk`.

Linux guest qualification defaults to KVM and fails if `/dev/kvm` is absent or
unusable. It never silently selects TCG. Enable hardware virtualization in
firmware and use the host's normal KVM access policy. On systems that grant
KVM access through the `kvm` group, an administrator can add the developer
with `sudo usermod -aG kvm "$USER"`; start a new login session afterward. Do
not change `/dev/kvm` permissions. If KVM cannot be used, request TCG
explicitly with `MTS_ACCEL=tcg` for a portability/debug run; TCG is not a
substitute for the required KVM qualification profile.

The distro QEMU package is preferred. Comprehensive active-I/O removal
qualification additionally needs QEMU's Simple binary-tracing backend, the
text log backend used for live event observation, and the six storage/USB
events listed in the [MTS inventory](test-suite.md). Some
distribution builds omit these configure-time features. Check the installed
binary as described below; if it does not pass, follow the reproducible,
repo-local [trace-capable QEMU build procedure](qemu-trace.md). That local
binary remains separate from the system QEMU and can be selected per command.

## Verify the environment

From the repository root, verify the GNU toolchains, sanitizer support,
filesystem utilities, firmware, and QEMU before starting qualification:

```sh
command -v gcc ld.bfd ar objcopy make python3
command -v x86_64-w64-mingw32-gcc x86_64-w64-mingw32-ld
gcc -dumpmachine
x86_64-w64-mingw32-gcc -dumpmachine
ld.bfd -V | head -n 1
x86_64-w64-mingw32-ld -V | head -n 1
command -v mkfs.fat fsck.fat mmd mcopy mdir mtype
command -v mkfs.exfat fsck.exfat qemu-system-x86_64
test -f "$(python3 tests/guest/ovmf_firmware.py --kind code)"
test -f "$(python3 tests/guest/ovmf_firmware.py --kind vars)"
python3 -c "import ctypes.util; assert ctypes.util.find_library('mpfr'); assert ctypes.util.find_library('mpc')"
```

Confirm that GCC can compile and run both required sanitizer families:

```sh
mkdir -p build
printf 'int main(void) { return 0; }\n' |
  gcc -std=gnu17 -Wall -Wextra -Werror -pthread \
    -fsanitize=address,undefined -x c - -o build/sanitizer-probe
ASAN_OPTIONS=detect_leaks=0 ./build/sanitizer-probe
```

Confirm QEMU exposes and can initialize KVM. This check needs the same KVM
access as guest execution:

```sh
qemu-system-x86_64 -accel help
python3 tests/guest/qemu_accel.py \
  --qemu qemu-system-x86_64 --accel kvm
make check-image-deps check-usb-deps check-qemu-deps
```

Then check the required tracing features. A PASS verifies the event inventory,
opens a disposable QEMU Simple trace file, and observes a QMP event in the live
text trace log. The probe is device-free:

```sh
python3 tools/check_qemu_trace.py --qemu qemu-system-x86_64
```

If this trace check fails, the ordinary QEMU package can still run normal
guests, but the comprehensive active-I/O removal group is not available until
the separate local QEMU build passes the same check. A trace check does not
open storage devices.

The Makefile discovers OVMF from Fedora's `edk2/ovmf` and Debian/Ubuntu's
`OVMF` package layouts. To select another installed firmware pair, set
`OVMF_CODE_SOURCE` and `OVMF_VARS_SOURCE` to readable CODE and VARS files.
The guest runners copy VARS into their disposable workspace before boot.

## Build, create images, and run

From the repository root:

```sh
make -B -j4 binaries
make image
make usb-image
make run
```

`make image` updates the persistent development image under `.mangrove/`;
`make usb-image` writes a regular file under `build/`. `make fresh-image`
replaces the persistent development image and should be used only when a reset
is intended. `make run` boots the persistent development image and requires
KVM by default. Explicitly request software emulation with
`QEMU_ACCEL=tcg make run` when KVM is unavailable and emulation is appropriate.

Use the Make command-line `QEMU=/path/to/qemu-system-x86_64` override to select
a trace-capable local QEMU. Direct Python guest runners accept `--qemu`:

```sh
make QEMU="$PWD/build/qemu-trace/build/qemu-system-x86_64" \
  check-qemu-deps
```

The QEMU binary, its accelerator, and OVMF firmware must all be available
before guest runs. The trace-build guide records exact verification and
configuration commands.

## Run tests and qualification

`make test` runs the complete current host regression profile, including
sanitizer-backed host fixtures, MPFR/MPC math checks, exFAT checks, and host
filesystem workloads. GCC provides ASan, UBSan, and LeakSanitizer on Linux.
The standard MTS policy disables LeakSanitizer checks
(`ASAN_OPTIONS=detect_leaks=0`) while retaining ASan/UBSan. Leak detection can
be enabled for applicable tests with `ASAN_OPTIONS=detect_leaks=1 make test`;
individual recipes that explicitly set `detect_leaks=0` remain outside LSan
coverage. A Linux host MTS run with leak detection enabled has passed. Guest
campaigns use isolated images and default to KVM on Linux. `make test-all` is the full,
expensive qualification profile: it runs host checks plus roughly 140 guest
boots and requires 64 GiB of free workspace. Keep the evidence directory new
for each run.

```sh
make test
make test-guest MTS_OUTPUT="$PWD/build/mts-linux-guest"
make test-all MTS_OUTPUT="$PWD/build/mts-linux-comprehensive"
```

Run only the comprehensive guest side when host evidence is already valid:

```sh
make test-guest MTS_COMPREHENSIVE=1 \
  MTS_OUTPUT="$PWD/build/mts-linux-comprehensive-guest"
```

On Linux, do not override KVM with TCG for required qualification. These
commands use KVM by default and report an actionable error if KVM is not
available; a separate `MTS_ACCEL=tcg` run is an explicitly selected emulation
profile. The active-I/O removal test additionally requires the trace-capable
QEMU verified above. All guest tools operate on runner-owned virtual images;
they do not access physical disks or removable media.

Before the comprehensive profile, confirm the available space:

```sh
df -h .
```

The conservative admission requirement is 64 GiB for `make test-all` or
`make test-guest MTS_COMPREHENSIVE=1`. MTS retains aggregate evidence only
when a new `MTS_OUTPUT` path is supplied. See the [MTS guide](test-suite.md)
for workload, evidence, cleanup, timeout, and PASS/FAIL/INCOMPLETE semantics.

## Outputs and cleanup

The loader, kernel, programs, host tools, and qualification outputs are placed
under `build/` by default. Set `BUILD_DIR` to select another isolated output
tree; image population scripts receive the same directory from Make:

```sh
make BUILD_DIR=build/diagnostic usb-image
```

The persistent QEMU disk and its staged root remain under `.mangrove/` unless
`STATE_DIR` is overridden. `make clean` removes disposable `build/` output
and preserves persistent developer state. Do not use broad temporary-directory
cleanup to recover space; qualification cleanup is limited to runner-owned
artifacts.
