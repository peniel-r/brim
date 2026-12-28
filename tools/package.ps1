<#
.SYNOPSIS
    Package a built brim.exe as dist\brim-<version>-windows-x86_64.zip (+ .sha256) and optionally
    install it. Called by build.ps1 -Release and -Install.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Exe,
    [string] $OutputDir = (Join-Path $PSScriptRoot '../dist'),
    [switch] $Install,
    [string] $InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\brim'),
    [switch] $NoPath,
    [switch] $NoShortcut
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$project = Split-Path -Parent $PSScriptRoot

function Resolve-Absolute([string] $Path) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path).TrimEnd('\')
}

function Add-UserPath([string] $Directory, [string] $KeyName = 'Environment') {
    # The registry keeps entries such as %USERPROFILE%\bin intact; the .NET functions would expand them
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($KeyName, $true)
    try {
        $current = [string] $key.GetValue('Path', '', 'DoNotExpandEnvironmentNames')
        $entries = $current -split ';' | Where-Object { $_ }
        if (($entries | ForEach-Object { [Environment]::ExpandEnvironmentVariables($_).TrimEnd('\') }) -contains $Directory) { return }
        $key.SetValue('Path', (@($entries) + $Directory -join ';'), 'ExpandString')
    } finally { $key.Dispose() }
    [Environment]::SetEnvironmentVariable('BrimPathChanged', [NullString]::Value, 'User') # Stores nothing; tells running programs
    Write-Host "==> Added $Directory to the user PATH; open a new terminal to use it" -ForegroundColor Green
}

function Add-Shortcut([string] $Path, [string] $Target) {
    $shell = New-Object -ComObject WScript.Shell
    try {
        $shortcut = $shell.CreateShortcut($Path)
        $shortcut.TargetPath = $Target
        $shortcut.WorkingDirectory = Split-Path $Target
        $shortcut.Description = 'Brim status bar'
        $shortcut.Save()
    } finally { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shell) }
    Write-Host "==> Created the Start menu shortcut $Path" -ForegroundColor Green
}

function Add-Config([string] $From, [string] $To) {
    if (Test-Path -LiteralPath $To) {
        Write-Host "==> Kept your configuration $To"
        return
    }
    New-Item -ItemType Directory (Split-Path $To) -Force | Out-Null
    Copy-Item -LiteralPath $From $To
    Write-Host "==> Created the configuration $To" -ForegroundColor Green
}

function Install-Files([string] $From, [string] $To) {
    $target = Join-Path $To 'brim.exe'
    $running = Get-Process brim -ErrorAction Ignore | Where-Object Path -eq $target
    $commandLine = $running ? (Get-CimInstance Win32_Process -Filter "ProcessId=$($running.Id)").CommandLine : ''
    if ($running) {
        & $target msg quit | Out-Null
        if (-not $running.WaitForExit(5000)) { throw 'The installed Brim did not close. Close it and try again.' }
    }
    try {
        New-Item -ItemType Directory $To -Force | Out-Null
        Copy-Item (Join-Path $From '*') $To -Recurse -Force
    } finally {
        if ($running) {
            # Keeps options such as --config
            $options = $commandLine -replace '^\s*("[^"]*"|\S+)\s*', ''
            if ($options) { Start-Process $target -ArgumentList $options } else { Start-Process $target }
            Write-Host '==> Restarted Brim' -ForegroundColor Green
        }
    }
}

$version = [regex]::Match((Get-Content (Join-Path $project 'src/app/app.h') -Raw), 'BRIM_VERSION\s+"([^"]+)"').Groups[1].Value
if (-not $version) { throw 'No BRIM_VERSION in src/app/app.h.' }
$OutputDir = Resolve-Absolute $OutputDir
$name = "brim-$version-windows-x86_64"
$stage = Join-Path $OutputDir ('.stage-' + [guid]::NewGuid().ToString('N'))
$package = Join-Path $stage $name
try {
    New-Item -ItemType Directory $package -Force | Out-Null
    Copy-Item $Exe, (Join-Path (Split-Path $Exe) 'brimc.exe') $package
    foreach ($file in 'README.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md') { Copy-Item (Join-Path $project $file) $package }
    Copy-Item (Join-Path $project 'docs'), (Join-Path $project 'icons'), (Join-Path $project 'fonts') $package -Recurse
    Copy-Item (Join-Path $project 'examples/brim.lua') (Join-Path $package 'brim.lua')
    New-Item -ItemType Directory (Join-Path $package 'examples') | Out-Null
    Copy-Item (Join-Path $project 'examples/modules'), (Join-Path $project 'examples/themes') (Join-Path $package 'examples') -Recurse # The docs link to them
    Set-Content (Join-Path $package 'VERSION') $version

    $zip = Join-Path $OutputDir "$name.zip"
    Compress-Archive -Path $package -DestinationPath $zip -Force
    "$((Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant())  $name.zip" | Set-Content "$zip.sha256"
    Write-Host "==> Wrote $zip" -ForegroundColor Green

    if ($Install) {
        $InstallDir = Resolve-Absolute $InstallDir
        Add-Config (Join-Path $package 'brim.lua') (Join-Path $env:APPDATA 'brim\brim.lua')
        Install-Files $package $InstallDir
        if (-not $NoPath) { Add-UserPath $InstallDir }
        if (-not $NoShortcut) {
            Add-Shortcut (Join-Path ([Environment]::GetFolderPath('Programs')) 'Brim.lnk') (Join-Path $InstallDir 'brim.exe')
        }
        Write-Host "==> Installed to $InstallDir" -ForegroundColor Green
    }
} finally {
    Remove-Item $stage -Recurse -Force -ErrorAction Ignore
}
