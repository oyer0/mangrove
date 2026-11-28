# Trace-capable QEMU for guest qualification

Mangrove's standard and comprehensive guest profiles use the host's QEMU
binary. The comprehensive active-I/O removal test additionally requires
QEMU's Simple and log trace backends, plus these events:

```text
bdrv_co_pwritev_part
scsi_disk_new_request
scsi_disk_dma_command_WRITE
usb_msd_cmd_complete
usb_msd_cmd_cancel
usb_port_detach
```

QEMU selects tracing backends at configure time. The Simple backend records a
binary trace file; the log backend supplies live text events so the test can
observe a guest-origin write and request USB removal while that write is
still pending. The test keeps the same SCSI/USB event ordering assertions.
QEMU's [tracing guide](https://www.qemu.org/docs/master/devel/tracing.html)
describes the Simple backend and trace files.

## Prefer the host package

Install the platform's normal QEMU package first, then check the actual
executable:

```sh
python3 tools/check_qemu_trace.py --qemu qemu-system-x86_64
```

The check verifies the event inventory and user-mode networking, starts a
device-free QEMU process, creates a Simple trace file, and confirms that the
log backend records a QMP event as text. It uses TCG only for this capability
probe and opens no storage device. The guest profile itself still
uses its platform's normal accelerator policy: Linux requires KVM by default,
Windows uses WHPX where available, and macOS uses HVF on Intel or TCG for an
x86-64 guest on Apple Silicon.

If the distribution binary fails this check, build an unmodified signed QEMU
release in repository-local ignored storage. The resulting executable stays
separate from the operating system's QEMU package.

## Linux build

Install build dependencies once. Fedora:

```sh
sudo dnf install gcc make meson ninja-build pkgconf-pkg-config python3 \
  curl xz gnupg2 gnupg2-dirmngr glib2-devel pixman-devel libslirp-devel \
  zlib-devel kernel-headers
```

Debian or Ubuntu:

```sh
sudo apt-get update
sudo apt-get install build-essential meson ninja-build pkg-config python3 \
  python3-venv python3-pip curl xz-utils gnupg dirmngr libglib2.0-dev \
  libpixman-1-dev libslirp-dev zlib1g-dev linux-libc-dev
```

Download QEMU 11.1.3, the latest stable release listed on the QEMU download
page when this version was recorded, and verify its detached signature with
the release manager key published by that page. The isolated keyring does not
alter the developer's personal GPG keyring:

```sh
set -eu
trace_root="$PWD/build/qemu-trace"
version=11.1.3
key=CEACC9E15534EBABB82D3FA03353C9CEF108B584
mkdir -p "$trace_root/download" "$trace_root/source" "$trace_root/build" \
  "$trace_root/gnupg"
chmod 700 "$trace_root/gnupg"
curl -fL "https://download.qemu.org/qemu-$version.tar.xz" \
  -o "$trace_root/download/qemu-$version.tar.xz"
curl -fL "https://download.qemu.org/qemu-$version.tar.xz.sig" \
  -o "$trace_root/download/qemu-$version.tar.xz.sig"
gpg --homedir "$trace_root/gnupg" --batch --keyserver hkps://keys.openpgp.org \
  --recv-keys "$key"
fingerprint="$(gpg --homedir "$trace_root/gnupg" --with-colons \
  --fingerprint "$key" | awk -F: '$1 == "fpr" { print $10; exit }')"
test "$fingerprint" = "$key"
gpg --homedir "$trace_root/gnupg" --verify \
  "$trace_root/download/qemu-$version.tar.xz.sig" \
  "$trace_root/download/qemu-$version.tar.xz"
tar -xf "$trace_root/download/qemu-$version.tar.xz" -C "$trace_root/source"
```

The expected signer fingerprint is
`CEACC9E15534EBABB82D3FA03353C9CEF108B584`; confirm GPG reports a good
signature before using the source. The key and source URLs are published on
the [official QEMU download page](https://www.qemu.org/download/). Keep the
verified archive if the build host must remain offline later.

Configure an x86-64 system emulator with KVM, user-mode networking, Simple
tracing, and text logging. Disabling documentation and graphical frontends
keeps the build focused on the Mangrove guest runner. QEMU's release tarball includes its
Python build wheels; `PIP_NO_INDEX` and `--disable-download` prevent configure
from fetching dependencies:

```sh
set -eu
trace_root="$PWD/build/qemu-trace"
version=11.1.3
mkdir -p "$trace_root/build"
cd "$trace_root/build"
PIP_NO_INDEX=1 "$trace_root/source/qemu-$version/configure" \
  --disable-download \
  --prefix="$trace_root/install" \
  --target-list=x86_64-softmmu \
  --enable-kvm \
  --enable-slirp \
  --enable-trace-backends=simple,log \
  --disable-docs --disable-gtk --disable-sdl --disable-curses --disable-vnc
ninja qemu-system-x86_64
```

This build uses GNU GCC. KVM support is compiled in, but running the guest
still requires working `/dev/kvm` access. `--enable-slirp` is required because
guest runner configurations use QEMU user-mode networking. No QEMU tests or
installed system files are needed. The executable is
`build/qemu-trace/build/qemu-system-x86_64`.

## macOS source build

Homebrew's QEMU is preferred when it passes the preflight. If it does not,
install the local source-build dependencies:

```sh
brew install gnupg meson ninja pkgconf glib pixman libslirp
```

Use the signed source download steps above, then configure without KVM. On an
Intel Mac, enable HVF; on Apple Silicon, omit it because Mangrove's x86-64
guest uses TCG there:

```sh
set -eu
trace_root="$PWD/build/qemu-trace"
version=11.1.3
cd "$trace_root/build"
gcc_version="$(brew list --versions gcc | awk '{print $2}')"
qemu_cc="$(brew --prefix gcc)/bin/gcc-${gcc_version%%.*}"
hvf_args=()
if [ "$(uname -m)" = x86_64 ]; then
  hvf_args+=(--enable-hvf)
fi
CC="$qemu_cc" PIP_NO_INDEX=1 "$trace_root/source/qemu-$version/configure" \
  --disable-download \
  --prefix="$trace_root/install" \
  --target-list=x86_64-softmmu \
  --enable-slirp \
  --enable-trace-backends=simple,log \
  --disable-docs --disable-gtk --disable-sdl --disable-curses --disable-vnc \
  "${hvf_args[@]}"
ninja qemu-system-x86_64
```

This source-build procedure is documented for macOS but has not been platform
qualified by the Linux host run.

## Windows source build

The WinGet QEMU package is preferred on Windows when it passes the trace
preflight. If it does not, QEMU's upstream build guide supports MSYS2 MinGW
hosts. The following UCRT64 procedure keeps the upstream release and build
under ignored `build/`; it is documented from QEMU's build instructions but
has not been executed as part of Mangrove's Windows qualification.

Open the MSYS2 UCRT64 shell, update MSYS2, and install the local build tools:

```sh
pacman -Syu
pacman -S --needed base-devel bison flex gnupg curl xz \
  mingw-w64-ucrt-x86_64-toolchain \
  mingw-w64-ucrt-x86_64-glib2 \
  mingw-w64-ucrt-x86_64-pixman \
  mingw-w64-ucrt-x86_64-libslirp \
  mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-python
```

QEMU's Windows build runs Python steps that create symbolic links. Enable
Windows Developer Mode, or build from a shell with the required symbolic-link
privilege, before configuring. The prebuilt WinGet package does not need this
build permission.

From the repository root in the same shell, use the signed-source download
procedure above with `trace_root="$PWD/build/qemu-trace"`. Then configure and
build the x86-64 Windows host emulator with WHPX, user-mode networking, and
both required tracing backends:

```sh
set -eu
trace_root="$PWD/build/qemu-trace"
version=11.1.3
cd "$trace_root/build"
PIP_NO_INDEX=1 "$trace_root/source/qemu-$version/configure" \
  --disable-download \
  --prefix="$trace_root/install" \
  --target-list=x86_64-softmmu \
  --enable-whpx \
  --enable-slirp \
  --enable-trace-backends=simple,log \
  --disable-docs --disable-gtk --disable-sdl --disable-curses --disable-vnc
ninja
test -f qemu-system-x86_64.exe
```

Select it in PowerShell and repeat all three checks before guest qualification:

```powershell
$msys2 = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' }
$env:PATH = "$msys2\ucrt64\bin;$env:PATH"
$env:MANGROVE_QEMU_BIN = (Resolve-Path .\build\qemu-trace\build).Path
$env:OVMF_CODE_SOURCE = (Join-Path $env:ProgramFiles 'qemu\share\edk2-x86_64-code.fd').Replace('\','/')
$env:OVMF_VARS_SOURCE = (Join-Path $env:ProgramFiles 'qemu\share\edk2-i386-vars.fd').Replace('\','/')
if (-not (Test-Path $env:OVMF_CODE_SOURCE) -or -not (Test-Path $env:OVMF_VARS_SOURCE)) {
  throw 'Select a matching OVMF CODE/VARS pair with OVMF_CODE_SOURCE and OVMF_VARS_SOURCE.'
}
$qemu = Join-Path $env:MANGROVE_QEMU_BIN 'qemu-system-x86_64.exe'
& $qemu -accel help
python tools/check_qemu_trace.py --qemu $qemu
python tests/guest/qemu_accel.py --qemu $qemu --accel whpx
```

`build-windows.ps1` adds MSYS2 UCRT64 DLLs to the child process path. Keep
`MANGROVE_QEMU_BIN` set in PowerShell or set `QemuBin` in
`build/windows.local.psd1` to make the wrapper select this executable. Review
the [upstream QEMU Windows build instructions](https://www.qemu.org/docs/master/devel/build-environment.html#windows) if its MSYS2 prerequisites change.

## Verify and select the executable

Check the trace events, both trace outputs, QEMU networking, and KVM support
before running the affected group:

```sh
qemu="$PWD/build/qemu-trace/build/qemu-system-x86_64"
"$qemu" -accel help
"$qemu" -netdev help | grep -x user
python3 tools/check_qemu_trace.py --qemu "$qemu"
python3 tests/guest/qemu_accel.py --qemu "$qemu" --accel kvm
```

The final command is Linux-only and requires normal KVM permissions. The
active-I/O runner uses `-d trace:bdrv_co_pwritev_part` to activate QEMU's live
log output while its `-trace events=...,file=...` option records the selected
events in the Simple binary trace. On
macOS, inspect `-accel help` and use the configured HVF or TCG policy instead.
Set `QEMU` for a Make invocation to use the local binary without replacing the
system package:

```sh
make QEMU="$PWD/build/qemu-trace/build/qemu-system-x86_64" \
  test-guest MTS_COMPREHENSIVE=1 \
  MTS_OUTPUT="$PWD/build/mts-guest-comprehensive"
```

Direct Python guest runners accept `--qemu /path/to/qemu-system-x86_64`.
Retain a new output directory for each qualification run. Once dependencies
and any required QEMU build are present locally, Mangrove builds and
qualification do not need network access.
