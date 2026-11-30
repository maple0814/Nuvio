param(
    [ValidateRange(1, 32)]
    [int]$Items = 20,
    [ValidateRange(10, 28800)]
    [int]$Seconds = 12,
    [ValidateRange(0.5, 3.0)]
    [double]$Scale = 1.0,
    [string]$Report = '',
    [switch]$TrackApplications
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'out\build\release\Nuvio.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Run scripts\build.ps1 first.' }
if (!$Report) {
    $mode = if ($TrackApplications) { 'tracking' } else { 'smoke' }
    $Report = Join-Path $root "out\reports\$mode-$Items-items-$Scale-scale.json"
}
$Report = [System.IO.Path]::GetFullPath($Report)
$invariantScale = $Scale.ToString([System.Globalization.CultureInfo]::InvariantCulture)
$arguments = "--smoke-test --items $Items --duration $Seconds --test-scale $invariantScale --report `"$Report`""
if ($TrackApplications) { $arguments += ' --track-applications' }
$process = Start-Process -FilePath $exe -ArgumentList $arguments -WindowStyle Hidden -PassThru
try {
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds + 30)
    while (!$process.WaitForExit(1000) -and [DateTime]::UtcNow -lt $deadline) { }
    if (!$process.HasExited) {
        $process.Kill()
        throw 'Smoke test timed out.'
    }
    $process.Refresh()
    if ($process.ExitCode -ne 0) {
        $errorReport = "$Report.error.txt"
        if (Test-Path -LiteralPath $errorReport) { Get-Content -LiteralPath $errorReport | Write-Host }
        throw "Smoke test failed with exit code $($process.ExitCode)."
    }
} finally {
    $process.Dispose()
}
$result = Get-Content -LiteralPath $Report -Raw | ConvertFrom-Json
if (!$result.smoke_test_passed) { throw 'Smoke test did not pass.' }
$privatePeak = ($result.samples | Measure-Object -Property private_working_set -Maximum).Maximum
$workingSetPeak = ($result.samples | Measure-Object -Property working_set -Maximum).Maximum
$commitPeak = ($result.samples | Measure-Object -Property private_commit -Maximum).Maximum
[pscustomobject]@{
    Items = $result.items
    ApplicationTracking = $result.application_tracking
    Scale = $result.scale
    PrivateWorkingSetPeakMiB = [Math]::Round($privatePeak / 1MB, 2)
    TotalWorkingSetPeakMiB = [Math]::Round($workingSetPeak / 1MB, 2)
    PrivateCommitPeakMiB = [Math]::Round($commitPeak / 1MB, 2)
    IdleRenderingStopped = $result.idle_render_passed
    IdleCpuOneCorePercent = $result.idle_cpu_one_core_percent
    MeanActiveFrameIntervalMs = $result.mean_active_frame_interval_ms
    Report = $Report
} | Format-List
