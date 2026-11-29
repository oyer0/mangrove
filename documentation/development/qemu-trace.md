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
preflight. If it does not, QEMU's upstream build guide supports MSYS2 UCRT64.
The commands below keep the verified source, build, and install under ignored
`build/` while PowerShell remains the interactive shell. They have been used
to build and qualify QEMU 11.1.3 with UCRT64 GCC, WHPX, slirp, and the Simple
and log trace backends.

Update MSYS2 and install these additional packages from PowerShell. If the
update asks to close the terminal, run the update again in a new PowerShell
session before installing packages:

```powershell
$msys2 = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' }
$env:MSYSTEM = 'UCRT64'
$env:CHERE_INVOKING = '1'
& (Join-Path $msys2 'usr\bin\pacman.exe') -Syu
if ($LASTEXITCODE -ne 0) { throw 'MSYS2 update failed' }
& (Join-Path $msys2 'usr\bin\pacman.exe') -S --needed `
  base-devel bison flex gnupg curl xz `
  mingw-w64-ucrt-x86_64-gcc `
  mingw-w64-ucrt-x86_64-binutils `
  mingw-w64-ucrt-x86_64-glib2 `
  mingw-w64-ucrt-x86_64-pixman `
  mingw-w64-ucrt-x86_64-libslirp `
  mingw-w64-ucrt-x86_64-meson `
  mingw-w64-ucrt-x86_64-ninja `
  mingw-w64-ucrt-x86_64-pkgconf `
  mingw-w64-ucrt-x86_64-python `
  mingw-w64-ucrt-x86_64-python-pip `
  mingw-w64-ucrt-x86_64-python-setuptools `
  mingw-w64-ucrt-x86_64-python-wheel
if ($LASTEXITCODE -ne 0) { throw 'QEMU build dependencies failed to install' }
```

From the repository root, download the QEMU archive and detached signature
and verify the release manager's published fingerprint in an isolated,
repository-local keyring. This does not change the user's GPG configuration.
The extraction helper requires Python 3.12 or newer and a new, empty
destination directory:

```powershell
$msys2 = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' }
$traceRoot = Join-Path $PWD 'build/qemu-trace'
$download = Join-Path $traceRoot 'download'
New-Item -ItemType Directory -Force $download | Out-Null
$version = '11.1.3'
$key = 'CEACC9E15534EBABB82D3FA03353C9CEF108B584'
$archive = Join-Path $download "qemu-$version.tar.xz"
$signature = "${archive}.sig"
$gnupg = Join-Path $traceRoot 'gnupg'
New-Item -ItemType Directory -Force $gnupg | Out-Null
Invoke-WebRequest "https://download.qemu.org/qemu-$version.tar.xz" -OutFile $archive
Invoke-WebRequest "https://download.qemu.org/qemu-$version.tar.xz.sig" -OutFile $signature
$gpg = Join-Path $msys2 'usr\bin\gpg.exe'
& $gpg --homedir $gnupg --batch --keyserver hkps://keys.openpgp.org `
  --recv-keys $key
if ($LASTEXITCODE -ne 0) { throw 'QEMU signing key retrieval failed' }
$fingerprintRecord = & $gpg --homedir $gnupg --with-colons --fingerprint $key |
  Where-Object { $_.StartsWith('fpr:') } | Select-Object -First 1
if (-not $fingerprintRecord -or $fingerprintRecord.Split(':')[9] -ne $key) {
  throw 'QEMU signing key fingerprint mismatch'
}
& $gpg --homedir $gnupg --batch --verify $signature $archive
if ($LASTEXITCODE -ne 0) { throw 'QEMU source signature verification failed' }

$archive = Join-Path $traceRoot 'download/qemu-11.1.3.tar.xz'
$source = Join-Path $traceRoot 'source'
$python = Join-Path $msys2 'ucrt64\bin\python.exe'
if (-not (Test-Path -LiteralPath $python)) {
  throw 'Install the MSYS2 UCRT64 Python package before extracting QEMU source'
}
& $python tools/extract_qemu_windows.py `
  --archive $archive --destination $source --version 11.1.3
if ($LASTEXITCODE -ne 0) { throw 'QEMU source extraction failed' }
```

Windows 11 Developer Mode does not consistently make PowerShell 5.1's
`New-Item -ItemType SymbolicLink` succeed: it can still report that
administrator privilege is required. In the same non-elevated session,
`cmd /c mklink /D` and Python's `os.symlink` work. On Windows, Python must be
given `target_is_directory=True` for directory links; relying on its default
can create a file-tagged symlink when the target does not yet exist. The
helper requires a destination below the resolved checkout and rejects
symlink/junction ancestors, unsafe archive paths, and hard links. It extracts
regular archive entries before creating links with the correct target type and
skips only QEMU's Unix-only `/opt/X11/include` link. Windows Developer Mode or
the Create symbolic links user right is still required for extraction and
QEMU's configure-time link setup. No administrator shell is needed when that
right is available.

Configure from the repository root and build with a bounded number of jobs:

```powershell
$env:MSYSTEM = 'UCRT64'
$env:CHERE_INVOKING = '1'
$env:PATH = "$msys2\ucrt64\bin;$msys2\usr\bin;$env:PATH"
$build = Join-Path $traceRoot 'build-windows'
New-Item -ItemType Directory -Force $build | Out-Null
$bash = Join-Path $msys2 'usr\bin\bash.exe'
$ninja = Join-Path $msys2 'ucrt64\bin\ninja.exe'
Push-Location $build
try {
  & $bash --noprofile --norc -c `
    'PIP_NO_INDEX=1 ../source/qemu-11.1.3/configure --disable-download --prefix=../install-windows --target-list=x86_64-softmmu --enable-whpx --enable-slirp --enable-trace-backends=simple,log --disable-docs --disable-gtk --disable-sdl --disable-curses --disable-vnc'
  if ($LASTEXITCODE -ne 0) { throw 'QEMU configure failed' }
  & $ninja -C . -j4
  if ($LASTEXITCODE -ne 0) { throw 'QEMU build failed' }
} finally {
  Pop-Location
}
```

Select the resulting executable in PowerShell and verify the trace and WHPX
capabilities before guest qualification:

```powershell
$qemu = Join-Path $build 'qemu-system-x86_64.exe'
$env:MANGROVE_QEMU_BIN = $build
& $qemu -accel help
python tools/check_qemu_trace.py --qemu $qemu
if ($LASTEXITCODE -ne 0) { throw 'QEMU trace preflight failed' }
python tests/guest/qemu_accel.py --qemu $qemu --accel whpx
if ($LASTEXITCODE -ne 0) { throw 'WHPX initialization failed' }
```

Set `QemuBin` in `build/windows.local.psd1` or `MANGROVE_QEMU_BIN` in
PowerShell for subsequent Mangrove commands. `build-windows.ps1` adds MSYS2
UCRT64 DLLs to its child process path and invokes GNU Make without changing
the user's persistent `PATH`. Review the [upstream QEMU Windows build
instructions](https://www.qemu.org/docs/master/devel/build-environment.html#windows)
if its MSYS2 prerequisites change.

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
