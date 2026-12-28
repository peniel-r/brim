<#
.SYNOPSIS
    Build, package, install or test Brim. Needs Zig 0.17.1 and Ninja. The build itself is described in mate.c.
.PARAMETER Task
    build  Compile to build/<mode> (default)
    test   Run the tests with undefined-behavior checks (Zig)
    asan   Run the tests with AddressSanitizer (LLVM Clang)
    bench  Compile the release version and compare it with budgets.json
    check  test, asan and bench: run this before a commit
.PARAMETER Optimize
    Release (default) or Debug, which adds undefined-behavior checks. For the build task.
.PARAMETER Release
    Build and write a release zip and its SHA256 file to dist.
.PARAMETER Install
    Build the release package (as -Release) and copy it to -InstallDir, add that folder to the
    user PATH and create a Start menu shortcut. Creates %APPDATA%\brim\brim.lua if there is none. Restarts Brim if it runs from there.
.PARAMETER InstallDir
    Install location for -Install. Defaults to %LOCALAPPDATA%\Programs\brim.
.PARAMETER NoPath
    With -Install: do not add the install directory to the user PATH.
.PARAMETER NoShortcut
    With -Install: do not create a Start menu shortcut.
.EXAMPLE
    pwsh -File ./build.ps1 -Optimize Debug
    pwsh -File ./build.ps1 -Release
    pwsh -File ./build.ps1 -Install
    pwsh -File ./build.ps1 check
#>
[CmdletBinding()]
param(
    [ValidateSet('build', 'test', 'asan', 'bench', 'check')]
    [string] $Task = 'build',
    [ValidateSet('Release', 'Debug')]
    [string] $Optimize = 'Release',
    [switch] $Release,
    [switch] $Install,
    [ValidateNotNullOrEmpty()]
    [string] $InstallDir,
    [switch] $NoPath,
    [switch] $NoShortcut
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-Location $PSScriptRoot

if (-not $Install -and ($InstallDir -or $NoPath -or $NoShortcut)) {
    throw '-InstallDir, -NoPath and -NoShortcut require -Install.'
}
$package = $Release -or $Install
if ($package -and ($Task -ne 'build' -or $Optimize -ne 'Release')) {
    throw '-Release and -Install always package the optimized build and cannot be combined with a task or -Optimize Debug.'
}

function Invoke-Mate([string[]] $Arguments) {
    New-Item -ItemType Directory -Force "build/$($Arguments[0])" | Out-Null
    # Ninja keeps every thread busy. A lower priority and a quarter of the threads left free keep the PC responsive.
    # The compilers inherit both from this process, which gets its own back: the benchmark and Brim must run normally.
    $self = Get-Process -Id $PID
    $priority = $self.PriorityClass
    $affinity = $self.ProcessorAffinity
    $threads = [Environment]::ProcessorCount
    try {
        $self.PriorityClass = 'BelowNormal'
        if ([long]$affinity -eq (1L -shl $threads) - 1) { # Not if someone chose the threads, or with 64 and more
            $self.ProcessorAffinity = [IntPtr]((1L -shl ($threads - ($threads -shr 2))) - 1)
        }
        & ./mate.exe @Arguments | Out-Host
    } finally {
        $self.ProcessorAffinity = $affinity
        $self.PriorityClass = $priority
    }
    if ($LASTEXITCODE -ne 0) { throw "mate $Arguments failed ($LASTEXITCODE)." }
}
function Get-Output([string] $Mode) {
    Get-ChildItem "build/$Mode/bin" -Recurse -Filter brim.exe | Select-Object -First 1 -ExpandProperty FullName
}

$zigVersion = '0.17.1'
if (-not (Get-Command zig -ErrorAction Ignore) -or (zig version) -ne $zigVersion) {
    throw "Zig $zigVersion must be on PATH: https://ziglang.org/download/"
}
if (-not (Get-Command ninja -ErrorAction Ignore)) { throw 'Ninja must be on PATH: https://ninja-build.org' }
if ($Task -in 'asan', 'check' -and -not (Get-Command clang -ErrorAction Ignore)) {
    throw 'The asan task needs LLVM Clang with its AddressSanitizer runtime on PATH, for example llvm-mingw.'
}

# mate.exe rebuilds itself when mate.c changes; this covers the first build and a new mate.h
$sources = Get-Item mate.c, vendor/mate/mate.h
$built = Get-Item mate.exe -ErrorAction Ignore
if (-not $built -or ($sources | Where-Object LastWriteTime -gt $built.LastWriteTime)) {
    zig cc -w mate.c -o mate.exe
    if ($LASTEXITCODE -ne 0) { throw 'mate.c did not compile.' }
}

$mode = $Optimize.ToLowerInvariant()
switch ($Task) {
    'build' {
        Invoke-Mate $mode
        $exe = Get-Output $mode
        Copy-Item icons, fonts (Split-Path $exe) -Recurse -Force # Brim looks for them beside itself
        if ($package) {
            $packageArgs = @{ Exe = $exe; Install = $Install; NoPath = $NoPath; NoShortcut = $NoShortcut }
            if ($InstallDir) { $packageArgs.InstallDir = $InstallDir }
            ./tools/package.ps1 @packageArgs
        } else {
            Write-Host "==> Built $exe" -ForegroundColor Green
        }
    }
    { $_ -in 'test', 'check' } { Invoke-Mate 'debug', 'test' }
    { $_ -in 'asan', 'check' } { Invoke-Mate 'asan' }
    { $_ -in 'bench', 'check' } { Invoke-Mate 'release'; ./tools/bench.ps1 -Exe (Get-Output 'release') }
}
