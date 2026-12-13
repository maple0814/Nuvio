param(
    [ValidateSet('release','debug')][string]$Preset = 'release',
    [ValidateSet('settings','border-opacity','tray','interactions','monitor-follow','quick-search','status-appearance','status-tray')]
    [string[]]$Suite = @('settings','border-opacity','tray','interactions','monitor-follow','quick-search','status-appearance','status-tray'),
    [switch]$IndexedFixture,
    [string]$Output = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$Output) { $Output = Join-Path $root ('out\reports\ui-' + $Preset + '-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff')) }
$Output = [IO.Path]::GetFullPath($Output)
if (Get-Process -Name Nuvio,WinDock -ErrorAction SilentlyContinue) { throw 'Close Nuvio and any older WinDock instance before starting the UI suite.' }
if ($Suite -contains 'quick-search') {
    $backendRunning = [bool](Get-Process Everything -ErrorAction SilentlyContinue)
    if ($backendRunning -ne [bool]$IndexedFixture) {
        throw 'Use -IndexedFixture with the prepared Everything index, or close Everything to verify degraded search.'
    }
}
[void][IO.Directory]::CreateDirectory($Output)
$powershell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$summary = foreach ($name in $Suite) {
    if (Get-Process -Name Nuvio,WinDock -ErrorAction SilentlyContinue) { throw "A Nuvio or WinDock instance is still running; see $Output" }
    $directory = Join-Path $Output $name
    [void][IO.Directory]::CreateDirectory($directory)
    $report = Join-Path $directory 'results.json'
    $log = Join-Path $directory 'run.log'
    $arguments = @('-STA','-NoProfile','-ExecutionPolicy','Bypass','-File',(Join-Path $PSScriptRoot "test-$name.ps1"),'-Preset',$Preset,'-Report',$report)
    if ($name -eq 'quick-search' -and $IndexedFixture) { $arguments += '-IndexedFixture' }
    Write-Host "Running $name ($Preset) ..."
    $ErrorActionPreference = 'Continue'
    try { & $powershell @arguments 2>&1 | Out-File -LiteralPath $log -Encoding utf8; $code = $LASTEXITCODE }
    finally { $ErrorActionPreference = 'Stop' }
    $passed = $code -eq 0 -and (Test-Path -LiteralPath $report) -and (Get-Content -LiteralPath $report -Raw | ConvertFrom-Json).passed
    Write-Host "${name}: $(if ($passed) { 'PASS' } else { 'FAIL' }) ($log)"
    [pscustomobject]@{suite=$name;passed=[bool]$passed;exit_code=$code;log=$log;report=$report}
}
ConvertTo-Json -InputObject @($summary) -Depth 4 | Set-Content -LiteralPath (Join-Path $Output 'summary.json') -Encoding utf8
if ($summary.passed -contains $false) { throw "UI regression failed. See $Output" }
