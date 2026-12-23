<#
.SYNOPSIS
    Measure the running bar and compare it with budgets.json. Fails if a budget is exceeded.
    Shows a bar at the top of the screen for a few seconds; it reserves no space.
#>
param([Parameter(Mandatory)] [string] $Exe, [int] $Seconds = 20)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

function Get-Stats {
    $reply = & $Exe msg stats | Out-String | ConvertFrom-Json
    if (-not $reply.ok) { throw 'brim did not answer.' }
    $reply
}
# Cycles are counted at the processor's base speed
$cyclesPerSecond = 1e6 * (Get-ItemPropertyValue 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0' '~MHz')

$config = Join-Path ([IO.Path]::GetTempPath()) "brim-bench-$PID.lua"
'return { reserve_space = false }' | Set-Content $config
$process = Start-Process $Exe -ArgumentList '--config', "`"$config`"" -PassThru
try {
    Start-Sleep 3
    if ($process.HasExited) { throw 'brim ended early. Is another one running?' }
    $before = Get-Stats
    $clock = [Diagnostics.Stopwatch]::StartNew()
    Start-Sleep $Seconds
    $after = Get-Stats
    $elapsed = $clock.Elapsed.TotalSeconds
    $process.Refresh()
    $threads = $process.Threads.Count
}
finally {
    if (-not $process.HasExited) {
        & $Exe msg quit | Out-Null
        if (-not $process.WaitForExit(5000)) { Stop-Process -Id $process.Id; Write-Warning 'brim had to be stopped.' }
    }
    Remove-Item $config
}

$measured = [ordered]@{
    private_kb       = $after.private_kb
    threads          = $threads
    idle_cpu_percent = [math]::Round(($after.cpu_cycles - $before.cpu_cycles) / $elapsed / $cyclesPerSecond * 100, 3)
    redraw_us        = $after.redraw_us
    startup_us       = $after.startup_us
    exe_kb           = [math]::Round((Get-Item $Exe).Length / 1KB)
}
$budgets = Get-Content (Join-Path $PSScriptRoot '../budgets.json') -Raw | ConvertFrom-Json
$rows = foreach ($name in $measured.Keys) {
    [pscustomobject]@{ Metric = $name; Measured = $measured[$name]; Budget = $budgets.$name; Ok = $measured[$name] -le $budgets.$name }
}
$rows | Format-Table | Out-Host
"Redraws: $($after.redraws - $before.redraws) in $([math]::Round($elapsed)) s; Lua $($after.lua_kb) KB" | Out-Host
if ($rows.Ok -contains $false) { throw 'A budget was exceeded.' }
