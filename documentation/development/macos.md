# macOS development setup

macOS support is experimental and has not been thoroughly tested. Linux is
the recommended host for active development and complete qualification. The
known macOS limits are listed in the qualification section below.

Mangrove's macOS build uses GNU tools throughout: native Homebrew GCC for
host tools and tests, the `x86_64-elf` GCC/Binutils toolchain for the kernel
and userspace, and MinGW-w64 GCC/Binutils for the UEFI loader. Apple Clang,
Apple `make`, LLVM, and hosted macOS libraries are not substitutes for these
build tools.

This guide describes a fresh macOS setup. Install dependencies once; builds,
image creation, host tests, and QEMU tests then use the checkout and local
tools without a cloud service. Keep a full Git checkout because some
regressions compile production sources from historical repository revisions.

## Install available tooling

Install Apple's Command Line Tools and Homebrew, then follow Homebrew's
printed instructions for adding `brew` to `PATH`:

```sh
xcode-select --install
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
```

The commands below work with either the Intel or Apple Silicon Homebrew prefix
without embedding a user-specific path.

Use a full Git clone because some host regressions compile production sources
from earlier revisions. Run this once if the checkout is not already present:

```sh
git clone https://github.com/oyer0/mangrove.git
cd mangrove
```

After dependencies are installed, builds and qualification run from this local
checkout without network access.

Install the ordinary build toolchain:

```sh
brew install gcc x86_64-elf-gcc x86_64-elf-binutils mingw-w64 make python
```

Install the additional host and guest qualification tools:

```sh
brew install mpfr libmpc dosfstools mtools qemu socat e2fsprogs pkgconf
```

The Homebrew `gcc` formula supplies a versioned native GCC and its ASan and
UBSan runtimes. Mangrove's Makefile selects that compiler instead of the
Apple `gcc` alias. MPFR and MPC provide the independent math oracles used by
the host math qualification. The `x86_64-elf` formulae supply GNU ELF GCC and
Binutils (`ld`, `ar`, and `objcopy`); MinGW-w64 supplies the PE/COFF UEFI
compiler and linker. The project does not need a separately maintained
toolchain fork.

`dosfstools` and `mtools` provide FAT image formatting, checking, and file
operations. QEMU supplies the x86-64 emulator and bundled OVMF firmware.
`socat` is used by the optional headless monitor/capture workflows. The
standard MTS host and guest profiles also require regular-file-capable
`mkfs.exfat` and `fsck.exfat`; Apple's `fsck_exfat` operates on devices and
does not satisfy that requirement.

### Build exfatprogs locally

Homebrew does not currently provide an `exfatprogs` formula. The following
build keeps the upstream host tools under ignored `build/` and uses the
existing Mangrove image-only Linux-header definitions. It builds the exact
commands used by the MTS profiles; it does not install anything into macOS or
add a runtime dependency to Mangrove. The source archive is verified against
the SHA-256 already used by the Windows host-tool build.

```sh
set -eu
root="$PWD"
version=1.4.5
archive="$root/build/exfatprogs-$version.tar.xz"
source_parent="$root/build/toolchains"
source="$source_parent/exfatprogs-$version"
output="$root/build/macos-exfat/bin"
compat="$root/build/macos-exfat-compat"

mkdir -p "$root/build" "$source_parent" "$output" \
  "$compat/sys" "$compat/linux"
curl -fL "https://github.com/exfatprogs/exfatprogs/releases/download/$version/exfatprogs-$version.tar.xz" \
  -o "$archive"
echo '68464a07d90e9fda5475df68800b88eac2bc76076d157fd13cd8d936e0c369b0  '"$archive" \
  | shasum -a 256 -c -
tar -xf "$archive" -C "$source_parent"

cp tools/windows/exfat-compat/linux/fs.h "$compat/linux/fs.h"
cat > "$compat/byteswap.h" <<'EOF'
#include <libkern/OSByteOrder.h>
#define bswap_16(value) OSSwapInt16(value)
#define bswap_32(value) OSSwapInt32(value)
#define bswap_64(value) OSSwapInt64(value)
EOF
cat > "$compat/sys/sysmacros.h" <<'EOF'
#include <sys/types.h>
EOF

export PKG_CONFIG_PATH="$(brew --prefix e2fsprogs)/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
pkg-config --exists 'blkid >= 2.20'
gcc_version="$(brew list --versions gcc | awk '{print $2}')"
host_gcc="$(brew --prefix gcc)/bin/gcc-${gcc_version%%.*}"
cd "$source"
CC="$host_gcc" CPPFLAGS="-I$compat" ./configure --disable-static --disable-dependency-tracking
if ! grep -qx '#define __BITS_PER_LONG 64' config.h; then
  printf '\n#define __BITS_PER_LONG 64\n' >> config.h
fi
gmake -C lib -j2
gmake -C mkfs -j2
gmake -C fsck -j2
cp mkfs/mkfs.exfat fsck/fsck.exfat "$output/"
cd "$root"
export PATH="$output:$PATH"
mkfs.exfat --version
fsck.exfat --version
```

This source build is for disposable regular image files only. Do not pass a
device path to either tool. The compatibility include directory lives under
`build/`, and the only Linux header reused from the repository is Mangrove's
original, GPL-3.0-or-later shim. If Homebrew changes the `e2fsprogs` pkg-config
layout, set `PKG_CONFIG_PATH` to the directory containing its `blkid.pc` file.
Keep the downloaded archive and generated tools locally if the machine will
later build offline.

## Verify the environment

From the repository root, check the tool paths, compiler target formats,
sanitizer runtimes, math-oracle libraries, firmware, and QEMU acceleration:

```sh
export PATH="$PWD/build/macos-exfat/bin:$PATH"
command -v git gmake python3 qemu-system-x86_64 mkfs.fat fsck.fat mmd mcopy mdir mtype
command -v x86_64-elf-gcc x86_64-elf-ld x86_64-elf-ar x86_64-elf-objcopy
command -v x86_64-w64-mingw32-gcc x86_64-w64-mingw32-ld
x86_64-elf-gcc -dumpmachine
x86_64-w64-mingw32-gcc -dumpmachine
pkg-config --modversion mpfr mpc
export QEMU="$(brew --prefix qemu)/bin/qemu-system-x86_64"
export QEMU_PREFIX="$(brew --prefix qemu)"
export OVMF_CODE_SOURCE="$(python3 tests/guest/ovmf_firmware.py --kind code)"
export OVMF_VARS_SOURCE="$(python3 tests/guest/ovmf_firmware.py --kind vars)"
test -r "$OVMF_CODE_SOURCE" && test -r "$OVMF_VARS_SOURCE"
"$QEMU" -accel help
if [ "$(uname -m)" = x86_64 ]; then
  python3 tests/guest/qemu_accel.py --qemu "$QEMU" --accel hvf
else
  python3 tests/guest/qemu_accel.py --qemu "$QEMU" --accel tcg
fi
python3 tools/check_qemu_trace.py --qemu "$QEMU"
```

The expected compiler targets are `x86_64-elf` and `x86_64-w64-mingw32`.
The QEMU preflight checks both trace inventory and file output. Comprehensive
guest qualification requires QEMU's Simple binary-trace backend, its log
backend for live event observation, and the events listed in the [MTS
inventory](test-suite.md). If the Homebrew binary does not pass, use the
separate [trace-capable QEMU build procedure](qemu-trace.md).
`QEMU` selects a non-default emulator and `QEMU_PREFIX` locates its bundled
firmware. `OVMF_CODE_SOURCE` and `OVMF_VARS_SOURCE` may also be set directly
to another compatible firmware pair.

For a compiler sanitizer smoke check, derive the versioned Homebrew GCC name
and compile and run a small ASan/UBSan program:

```sh
gcc_version="$(brew list --versions gcc | awk '{print $2}')"
host_gcc="$(brew --prefix gcc)/bin/gcc-${gcc_version%%.*}"
printf 'int main(void) { return 0; }\n' > build/sanitizer-probe.c
"$host_gcc" -fsanitize=address,undefined -fno-sanitize-recover=all \
  build/sanitizer-probe.c -o build/sanitizer-probe
ASAN_OPTIONS=detect_leaks=0 ./build/sanitizer-probe
```

The MTS host fixtures use GCC ASan/UBSan instrumentation where configured.
Current recipes disable LeakSanitizer with `ASAN_OPTIONS=detect_leaks=0`;
allocation and reclamation assertions remain in the tests, but this is not an
LSan pass. Full math-oracle qualification requires x86-64 host execution.

## Build, image, and run

Use Homebrew GNU Make (`gmake`) from the repository root:

```sh
gmake -B -j4 binaries
gmake check-image-deps
gmake check-usb-deps
gmake check-qemu-deps
gmake usb-image
gmake run
```

`binaries` builds the loader, Pith, native libraries, services, and commands.
`usb-image` writes a regular GPT image under `build/`; it does not access
physical media. `run` updates and boots the persistent developer image under
`.mangrove/`. `fresh-image` explicitly replaces that persistent image and
should be used only when its existing state can be discarded. See
[the build and image guide](build-and-images.md) for isolated output
directories and the rest of the available targets.

The QEMU runner chooses HVF on Intel macOS when it initializes successfully;
on Apple Silicon it uses TCG to emulate the x86-64 guest. TCG also remains an
explicit choice through `gmake QEMU_ACCEL=tcg run`. No physical-device or
hardware boot claim follows from a QEMU run. The current `run-usb` target is
an alias of `run` and does not choose the `usb-image` output automatically.

## Host and guest qualification

Install the ordinary and qualification dependencies above before starting.
For an individual profile, each `MTS_OUTPUT` path must be new; keep it on the
checkout volume and allow 8 GiB free for host or standard guest MTS. The
comprehensive profile admits with 64 GiB free. The runner uses local Git
history, local compilers, local images, QEMU, and the installed firmware, and
does not require internet access after setup.

When starting a new terminal, add the repository-local exfatprogs tools to
that shell's `PATH` before running MTS:

```sh
export PATH="$PWD/build/macos-exfat/bin:$PATH"
```

```sh
gmake test
gmake test-guest MTS_OUTPUT="$PWD/build/mts-macos-guest"
gmake test-all MTS_OUTPUT="$PWD/build/mts-macos-all"
```

`gmake test` runs the serial host MTS profile. `gmake test-guest` runs the
standard guest profile. `gmake test-all` runs the comprehensive host and
guest profile (about 140 guest boots in the current inventory). To run only
the comprehensive guest profile after host qualification, use:

```sh
gmake test-guest MTS_COMPREHENSIVE=1 MTS_OUTPUT="$PWD/build/mts-macos-guest-all"
```

On Intel Macs, the default QEMU accelerator is HVF; on Apple Silicon it is
TCG. A requested accelerator that cannot initialize fails preflight. Set
`MTS_ACCEL=tcg` to choose software emulation explicitly. Keep separate output
directories for repeated or concurrent runs, and do not reuse a retained
failure workspace as a new output.

## macOS qualification limits

The forced cross-target build was executed on Apple Silicon with Homebrew GNU
GCC 16.2.0. The unchanged host MTS profile has an Apple Silicon limitation:
`tests/kernel/system_clock_test.c` compiles the kernel's x86 `rdtsc` sampler,
which native ARM GCC cannot compile. A temporary host fixture can replace only
that hardware sampler to check the remaining clock logic; it is an adapted
run, not an unmodified `gmake test` pass. The host MPFR math oracles also
require x86-64 host execution. These checks are not reported as passed on
Apple Silicon by the setup procedure above.

The existing Apple Silicon exFAT measurements used exfat-utils 1.4.0 with a
temporary CLI adapter for focused tests. The local exfatprogs build above is
intended to supply the MTS commands and is not itself evidence of an MTS pass.
No equivalent native Intel macOS qualification is recorded. Host fixtures and
QEMU tests do not establish physical hardware behavior, and the Apple Silicon
TCG path does not establish HVF behavior on Intel Macs.

## Shell and script differences

Image scripts use POSIX shell, Python, `dd`, and FAT tools. Homebrew GNU Make
is named `gmake`; invoke that command if macOS `make` is not GNU Make. The
Darwin QEMU firmware finder uses `QEMU_PREFIX` or `brew --prefix qemu`; no
user-specific path needs to be added to the repository.
