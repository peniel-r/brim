<#
.SYNOPSIS
    Build, test or run brim. The build itself is described in mate.c.
.PARAMETER Task
    build  Compile to build/<mode>
    run    Compile and start the bar
    test   Run the tests with undefined-behavior checks (Zig)
    asan   Run the tests with AddressSanitizer (LLVM Clang)
    bench  Compile the release version and compare it with budgets.json
    check  test, asan and bench: run this before a commit
.PARAMETER Release
    Optimize. Applies to build and run.
#>
[CmdletBinding()]
param(
    [ValidateSet('build', 'run', 'test', 'asan', 'bench', 'check')]
    [string] $Task = 'build',
    [switch] $Release
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-Location $PSScriptRoot

function Invoke-Mate([string[]] $Arguments) {
    New-Item -ItemType Directory -Force "build/$($Arguments[0])" | Out-Null
    & ./mate.exe @Arguments | Out-Host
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

$mode = $Release ? 'release' : 'debug'
switch ($Task) {
    'build' { Invoke-Mate $mode }
    'run' { Invoke-Mate $mode; Start-Process (Get-Output $mode) }
    { $_ -in 'test', 'check' } { Invoke-Mate 'debug', 'test' }
    { $_ -in 'asan', 'check' } { Invoke-Mate 'asan' }
    { $_ -in 'bench', 'check' } { Invoke-Mate 'release'; ./tools/bench.ps1 -Exe (Get-Output 'release') }
}
