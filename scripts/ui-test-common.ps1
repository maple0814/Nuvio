function New-DockTestProfile([string]$Executable, [string]$ReportPath) {
    if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw "Build Nuvio first: $Executable" }
    if (Get-Process -Name Nuvio,WinDock -ErrorAction SilentlyContinue) { throw 'Close Nuvio and any older WinDock instance before running an isolated UI test.' }
    $output = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($ReportPath))
    $directory = Join-Path $output ('profile-' + [Guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($directory)
    $directory
}

function Start-DockTestProcess([string]$Executable, [string]$ProfileDirectory) {
    Start-Process -FilePath $Executable -ArgumentList ('--profile-directory "{0}"' -f $ProfileDirectory) -PassThru -WindowStyle Hidden
}

function Wait-DockTestState([scriptblock]$Condition, [string]$Failure, [int]$Timeout = 5000) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 20
    } while ($clock.ElapsedMilliseconds -lt $Timeout)
    throw $Failure
}
