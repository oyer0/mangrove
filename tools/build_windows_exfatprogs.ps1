param(
    [Parameter(Mandatory = $true)]
    [string] $Msys2Root
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$version = '1.4.5'
$archiveHash = '68464a07d90e9fda5475df68800b88eac2bc76076d157fd13cd8d936e0c369b0'
$archive = Join-Path $repoRoot "build\exfatprogs-$version.tar.xz"
$sourceParent = Join-Path $repoRoot "build\toolchains\exfatprogs-$version"
$source = Join-Path $sourceParent "exfatprogs-$version"
$shim = Join-Path $PSScriptRoot 'windows\exfat-compat'
$output = Join-Path $repoRoot 'build\windows-exfat\bin'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$bash = Join-Path $Msys2Root 'usr\bin\bash.exe'
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
$cygpath = Join-Path $Msys2Root 'usr\bin\cygpath.exe'
$msysBin = Join-Path $Msys2Root 'usr\bin'
$gitUsrBin = Join-Path $env:ProgramFiles 'Git\usr\bin'

foreach ($requiredPath in @($bash, $tar, $cygpath,
        (Join-Path $Msys2Root 'usr\bin\gcc.exe'),
        (Join-Path $Msys2Root 'usr\bin\make.exe'))) {
    if (-not (Test-Path -LiteralPath $requiredPath)) {
        throw "Required MSYS2 tool is missing: $requiredPath"
    }
}
if (-not (Test-Path -LiteralPath (Join-Path $gitUsrBin 'diff.exe')) -or
    -not (Test-Path -LiteralPath (Join-Path $gitUsrBin 'cmp.exe'))) {
    throw 'The exfatprogs configure script requires GNU diff and cmp; install Git for Windows with its standard Unix utilities.'
}

if (-not (Test-Path -LiteralPath $archive)) {
    New-Item -ItemType Directory -Force -Path (Split-Path $archive) | Out-Null
    Invoke-WebRequest `
        -Uri "https://github.com/exfatprogs/exfatprogs/releases/download/$version/exfatprogs-$version.tar.xz" `
        -OutFile $archive
}
$actualHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actualHash -ne $archiveHash) {
    throw "exfatprogs source checksum mismatch: $actualHash"
}

if (-not (Test-Path -LiteralPath (Join-Path $source 'configure'))) {
    New-Item -ItemType Directory -Force -Path $sourceParent | Out-Null
    & $tar -xf $archive -C $sourceParent
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract the verified exfatprogs source archive.' }
}

$sourceUnix = (& $cygpath -u $source).Trim()
$shimUnix = (& $cygpath -u $shim).Trim()
$outputUnix = (& $cygpath -u $output).Trim()
$shellScript = @"
set -eu
cd '$sourceUnix'
export CC=/usr/bin/gcc
export ac_cv_c_bigendian=no
export ac_cv_header_fts_h=no
export ac_cv_lib_fts_fts_open=no
./configure --disable-static --disable-dependency-tracking
if ! grep -qx '#define __BITS_PER_LONG 64' config.h; then
  printf '\n#define __BITS_PER_LONG 64\n' >> config.h
fi
make -j2 CPPFLAGS='-I$shimUnix'
cp mkfs/mkfs.exfat.exe fsck/fsck.exfat.exe '$outputUnix/'
"@

$env:Path = "$msysBin;$gitUsrBin;$env:Path"
& $bash --noprofile --norc -c $shellScript
if ($LASTEXITCODE -ne 0) { throw 'Native MSYS2 GCC exfatprogs build failed.' }

$formatter = Join-Path $output 'mkfs.exfat.exe'
$checker = Join-Path $output 'fsck.exfat.exe'
if (-not (Test-Path $formatter) -or -not (Test-Path $checker)) {
    throw 'exfatprogs build did not produce both image formatter and checker.'
}
Get-FileHash -LiteralPath $formatter, $checker -Algorithm SHA256 |
    Select-Object Path, Hash | Format-Table -AutoSize
