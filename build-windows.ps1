param(
    [ValidateSet('build', 'image', 'fresh-image', 'test', 'guest', 'run', 'clean')]
    [string] $Task = 'build',
    [string] $Msys2Root,
    [string] $ElfToolchainBin,
    [string] $ElfToolPrefix,
    [string] $QemuBin,
    [string] $SanitizerGcc,
    [string] $ExfatToolsBin,
    [string] $WindowsCdb,
    [string] $WindowsSymbolCache,
    [string[]] $MakeArgument = @(),
    [switch] $WindowsHeap
)

$ErrorActionPreference = 'Stop'
$repoRoot = $PSScriptRoot
if ($WindowsHeap -and $Task -ne 'test') {
    throw '-WindowsHeap requires -Task test.'
}

$savedEnvironment = @{}
foreach ($name in 'MSYSTEM', 'CHERE_INVOKING', 'MANGROVE_UEFI_BIN', 'PYTHONPATH',
                  'Path', 'MANGROVE_SANITIZER_CC', 'MANGROVE_WINDOWS_CDB',
                  'MANGROVE_WINDOWS_SYMBOL_CACHE') {
    $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
Push-Location -LiteralPath $repoRoot
try {
    $localConfig = Join-Path $repoRoot 'build\windows.local.psd1'
    if (Test-Path -LiteralPath $localConfig) {
        $settings = Import-PowerShellDataFile -LiteralPath $localConfig
        if (-not $Msys2Root) { $Msys2Root = $settings.Msys2Root }
        if (-not $ElfToolchainBin) { $ElfToolchainBin = $settings.ElfToolchainBin }
        if (-not $ElfToolPrefix) { $ElfToolPrefix = $settings.ElfToolPrefix }
        if (-not $QemuBin) { $QemuBin = $settings.QemuBin }
        if (-not $SanitizerGcc) { $SanitizerGcc = $settings.SanitizerGcc }
        if (-not $ExfatToolsBin) { $ExfatToolsBin = $settings.ExfatToolsBin }
        if (-not $WindowsCdb) { $WindowsCdb = $settings.WindowsCdb }
        if (-not $WindowsSymbolCache) { $WindowsSymbolCache = $settings.WindowsSymbolCache }
    }
    if (-not $Msys2Root) { $Msys2Root = $env:MSYS2_ROOT }
    if (-not $ElfToolchainBin) { $ElfToolchainBin = $env:MANGROVE_ELF_TOOLCHAIN_BIN }
    if (-not $ElfToolPrefix) { $ElfToolPrefix = $env:MANGROVE_ELF_TOOL_PREFIX }
    if (-not $QemuBin) { $QemuBin = $env:MANGROVE_QEMU_BIN }
    if (-not $SanitizerGcc) { $SanitizerGcc = $env:MANGROVE_SANITIZER_CC }
    if (-not $ExfatToolsBin) { $ExfatToolsBin = $env:MANGROVE_EXFAT_TOOLS_BIN }
    if (-not $WindowsCdb) { $WindowsCdb = $env:MANGROVE_WINDOWS_CDB }
    if (-not $WindowsSymbolCache) { $WindowsSymbolCache = $env:MANGROVE_WINDOWS_SYMBOL_CACHE }
    if (-not $Msys2Root -or -not (Test-Path (Join-Path $Msys2Root 'usr\bin\make.exe'))) {
        throw 'Set Msys2Root in build/windows.local.psd1 or MSYS2_ROOT to the MSYS2 installation directory.'
    }

    $msysBin = Join-Path $Msys2Root 'usr\bin'
    $ucrtBin = Join-Path $Msys2Root 'ucrt64\bin'
    $gitBin = Join-Path $env:ProgramFiles 'Git\cmd'
    $qemuExecutable = $null
    if (-not $QemuBin) {
        $wingetQemu = Join-Path $env:ProgramFiles 'qemu'
        if (Test-Path (Join-Path $wingetQemu 'qemu-system-x86_64.exe')) { $QemuBin = $wingetQemu }
        else {
            $qemu = Get-Command qemu-system-x86_64.exe -CommandType Application -ErrorAction SilentlyContinue
            if ($qemu) { $QemuBin = Split-Path -Parent $qemu.Source }
        }
    }
    if ($QemuBin -and (Test-Path -LiteralPath (Join-Path $QemuBin 'qemu-system-x86_64.exe') -PathType Leaf)) {
        $qemuExecutable = (Join-Path $QemuBin 'qemu-system-x86_64.exe') -replace '\\', '/'
    } elseif ($Task -in 'guest', 'run') {
        throw 'Set QemuBin in build/windows.local.psd1 or install native Windows QEMU with WinGet.'
    }
    if (-not $ElfToolchainBin) { $ElfToolchainBin = Join-Path $repoRoot 'build\toolchains\x86_64-elf\bin' }
    if (-not $ElfToolPrefix) { $ElfToolPrefix = 'x86_64-elf' }
    if (-not [IO.Path]::IsPathRooted($ElfToolchainBin)) {
        $ElfToolchainBin = Join-Path $repoRoot $ElfToolchainBin
    }
    if (-not $ExfatToolsBin) {
        $ExfatToolsBin = Join-Path $repoRoot 'build\windows-exfat\bin'
    }
    elseif (-not [IO.Path]::IsPathRooted($ExfatToolsBin)) {
        $ExfatToolsBin = Join-Path $repoRoot $ExfatToolsBin
    }
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    $env:MANGROVE_UEFI_BIN = $ucrtBin -replace '\\', '/'
    $testSupportPath = Join-Path $repoRoot 'tests\shared'
    if ($env:PYTHONPATH) {
        $env:PYTHONPATH = "$testSupportPath$([IO.Path]::PathSeparator)$env:PYTHONPATH"
    } else {
        $env:PYTHONPATH = $testSupportPath
    }
    $toolPaths = @($ElfToolchainBin, $ExfatToolsBin)
    if ($qemuExecutable) { $toolPaths += $QemuBin }
    $env:Path = ($toolPaths + @($ucrtBin, $msysBin, $gitBin, $env:Path)) -join ';'

    if ($SanitizerGcc) {
        $env:MANGROVE_SANITIZER_CC = $SanitizerGcc
    }
    if ($WindowsCdb) {
        if (-not [IO.Path]::IsPathRooted($WindowsCdb)) {
            $WindowsCdb = Join-Path $repoRoot $WindowsCdb
        }
        $env:MANGROVE_WINDOWS_CDB = $WindowsCdb
    }
    if (-not $WindowsSymbolCache) {
        $WindowsSymbolCache = Join-Path $repoRoot 'build\windows-symbols'
    }
    if (-not [IO.Path]::IsPathRooted($WindowsSymbolCache)) {
        $WindowsSymbolCache = Join-Path $repoRoot $WindowsSymbolCache
    }
    $env:MANGROVE_WINDOWS_SYMBOL_CACHE = $WindowsSymbolCache

    $required = @('gcc', 'x86_64-w64-mingw32-gcc', 'ld',
                  "$ElfToolPrefix-gcc", "$ElfToolPrefix-ld", "$ElfToolPrefix-ar",
                  "$ElfToolPrefix-objcopy", "$ElfToolPrefix-nm", "$ElfToolPrefix-readelf",
                  'python3')
    foreach ($name in $required) {
        if (-not (Get-Command $name -ErrorAction SilentlyContinue)) {
            throw "Required tool not found on the process-local MSYS2 PATH: $name"
        }
    }

    $compilerCommand = Get-Command "$ElfToolPrefix-gcc" -ErrorAction Stop
    Write-Verbose "Using ELF compiler at $($compilerCommand.Source)"
    $compilerTarget = (& $compilerCommand.Source -dumpmachine).Trim()
    if ($LASTEXITCODE -ne 0 -or $compilerTarget -notmatch '^x86_64-') {
        throw "ELF compiler must target x86-64; found '$compilerTarget'."
    }
    $tlsProbe = Join-Path $repoRoot 'libc\src\errno.c'
    $probeName = 'windows-errno-probe-{0}.o' -f [Guid]::NewGuid().ToString('N')
    $probeObject = Join-Path (Join-Path $repoRoot 'build') $probeName
    New-Item -ItemType Directory -Force (Split-Path $probeObject) | Out-Null
    try {
        & $compilerCommand.Source -std=gnu17 -ffreestanding -fno-pic -fno-pie `
            -ftls-model=local-exec -nostdinc -Ilibc/include -Iinclude `
            -c $tlsProbe -o $probeObject
        if ($LASTEXITCODE -ne 0) { throw 'The ELF compiler failed the Mangrove TLS capability probe.' }
        $symbols = (& (Get-Command "$ElfToolPrefix-nm").Source $probeObject 2>&1 | Out-String)
        if ($LASTEXITCODE -ne 0) { throw "Unable to inspect TLS probe symbols: $symbols" }
        $readelf = Get-Command "$ElfToolPrefix-readelf"
        $relocations = (& $readelf.Source -r $probeObject 2>&1 | Out-String)
        if ($LASTEXITCODE -ne 0) { throw "Unable to inspect TLS probe relocations: $relocations" }
        $header = (& $readelf.Source -h $probeObject 2>&1 | Out-String)
        if ($LASTEXITCODE -ne 0 -or $header -notmatch 'Class:\s+ELF64' -or $header -notmatch 'Machine:\s+Advanced Micro Devices X86-64') {
            throw "The selected compiler did not produce an x86-64 ELF64 object: $header"
        }
        if ($symbols -match '__emutls' -or $relocations -notmatch 'R_X86_64_TPOFF32') {
            throw "The ELF compiler '$($compilerCommand.Source)' must emit native local-exec TLS. Symbols: $symbols Relocations: $relocations"
        }
    } finally {
        if (Test-Path -LiteralPath $probeObject) { Remove-Item -LiteralPath $probeObject }
    }

    $targets = @{
        build = @('binaries', '-B', '-j4')
        image = @('dev-image')
        'fresh-image' = @('fresh-image')
        test  = @('test')
        guest = @('test-guest')
        run   = @('run')
        clean = @('clean')
    }
    $makeArguments = @("ELF_TOOL_PREFIX=$ElfToolPrefix")
    if ($qemuExecutable) { $makeArguments += "QEMU=$qemuExecutable" }
    $makeArguments += @($targets[$Task]) + @($MakeArgument)
    if ($WindowsHeap) { $makeArguments += 'MTS_WINDOWS_HEAP=1' }
    & (Join-Path $msysBin 'make.exe') @makeArguments
    $makeExitCode = $LASTEXITCODE
} finally {
    Pop-Location
    foreach ($name in $savedEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process')
    }
}
exit $makeExitCode
