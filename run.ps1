<#
.SYNOPSIS
    Build (unless -NoBuild) and run Brim. Needs Zig 0.17.1 and Ninja. Stop it with: brim msg quit
.PARAMETER Config
    Configuration to use instead of %APPDATA%\brim\brim.lua.
#>
[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug')]
    [string] $Optimize = 'Release',
    [string] $Config,
    [switch] $NoBuild
)
$ErrorActionPreference = 'Stop'
$running = Get-Process brim -ErrorAction Ignore
if ($running) { throw "Brim is already running from $($running[0].Path). Close it first: & '$($running[0].Path)' msg quit" }
if (-not $NoBuild) { & (Join-Path $PSScriptRoot 'build.ps1') -Optimize $Optimize }
$bin = Join-Path $PSScriptRoot "build/$($Optimize.ToLowerInvariant())/bin"
$exe = Get-ChildItem $bin -Recurse -Filter brim.exe -ErrorAction Ignore | Select-Object -First 1 -ExpandProperty FullName
if (-not $exe) { throw "No brim.exe in $bin (build first)." }
$options = @{ FilePath = $exe } # Not `& $exe`, which would keep a caller that captures our output waiting
if ($Config) { $options.ArgumentList = '--config', "`"$((Resolve-Path $Config).Path)`"" }
Start-Process @options
Write-Host "==> Started. To stop it: & '$exe' msg quit" -ForegroundColor Green
