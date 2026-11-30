param(
    [ValidateRange(5, 28800)]
    [int]$Seconds = 20,
    [string]$Report = '',
    [switch]$Exercise
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'out\build\release\Nuvio.exe'
if (!$Report) { $Report = Join-Path $root 'out\reports\v02-normal-runtime.json' }
$Report = [IO.Path]::GetFullPath($Report)
if (!(Test-Path -LiteralPath $exe)) { throw 'Build the Release executable first.' }

if (!('WinDockLiveProbe' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class WinDockLiveProbe {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X,Y; }
    [DllImport("psapi.dll",SetLastError=true)] static extern bool QueryWorkingSet(IntPtr p,IntPtr b,int n);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr p,uint flags);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
    public static long PrivateWorkingSet(IntPtr process,long workingSet) {
        int bytes=checked((int)((workingSet/Environment.SystemPageSize+4096)*IntPtr.Size));
        for(int attempt=0;attempt<4;attempt++,bytes*=2) {
            IntPtr buffer=Marshal.AllocHGlobal(bytes);
            try {
                if(QueryWorkingSet(process,buffer,bytes)) {
                    long count=Marshal.ReadIntPtr(buffer).ToInt64(),pages=0;
                    for(long i=0;i<count;i++) {
                        long flags=Marshal.ReadIntPtr(buffer,checked((int)((i+1)*IntPtr.Size))).ToInt64();
                        if((flags & 0x100)==0) pages++;
                    }
                    return pages*Environment.SystemPageSize;
                }
                if(Marshal.GetLastWin32Error()!=24) throw new System.ComponentModel.Win32Exception();
            } finally { Marshal.FreeHGlobal(buffer); }
        }
        throw new Exception("QueryWorkingSet buffer did not stabilize");
    }
}
'@
}

$process = Get-Process | Where-Object { $_.Path -eq $exe -and $_.MainWindowTitle -eq 'Nuvio' } | Select-Object -First 1
if (!$process) {
    if (Get-Process | Where-Object { $_.Path -eq $exe }) {
        throw 'Nuvio is running with a dialog open or is otherwise unavailable; close that dialog and retry.'
    }
    $process = Start-Process -FilePath $exe -PassThru -WindowStyle Hidden
    Start-Sleep -Seconds 2
    $process.Refresh()
    if ($process.HasExited -or $process.MainWindowTitle -ne 'Nuvio') {
        throw 'Nuvio did not start. Close any existing instance or error dialog and retry.'
    }
}
$savedCursor = [WinDockLiveProbe+Point]::new()
[void][WinDockLiveProbe]::GetCursorPos([ref]$savedCursor)
$samples = [Collections.Generic.List[object]]::new()
$clock = [Diagnostics.Stopwatch]::StartNew()
$cpuStart = $process.TotalProcessorTime.TotalSeconds
try {
    for ($i = 0; $i -le $Seconds; $i++) {
        if ($i) { Start-Sleep -Milliseconds 1000 }
        $process.Refresh()
        if ($process.HasExited) { throw 'WinDock exited during sampling.' }
        if ($Exercise -and $i -ge 3 -and $i -lt ($Seconds - 3)) {
            $r = [WinDockLiveProbe+Rect]::new()
            [void][WinDockLiveProbe]::GetWindowRect($process.MainWindowHandle, [ref]$r)
            $fraction = 0.5 + [Math]::Sin($i * 1.1) * 0.26
            [void][WinDockLiveProbe]::SetCursorPos([int]($r.Left + ($r.Right - $r.Left) * $fraction), $r.Bottom - 42)
        } elseif ($Exercise) {
            [void][WinDockLiveProbe]::SetCursorPos($savedCursor.X, $savedCursor.Y)
        }
        $samples.Add([pscustomobject]@{
            seconds = [Math]::Round($clock.Elapsed.TotalSeconds, 3)
            working_set = $process.WorkingSet64
            private_working_set = [WinDockLiveProbe]::PrivateWorkingSet($process.Handle, $process.WorkingSet64)
            private_commit = $process.PrivateMemorySize64
            handles = $process.HandleCount
            gdi_objects = [WinDockLiveProbe]::GetGuiResources($process.Handle, 0)
            user_objects = [WinDockLiveProbe]::GetGuiResources($process.Handle, 1)
            cpu_seconds = $process.TotalProcessorTime.TotalSeconds
        })
    }
    $elapsed = $clock.Elapsed.TotalSeconds
    $result = [ordered]@{
        mode = 'normal application manager; real user pins and actual windows'
        pid = $process.Id
        exercise = [bool]$Exercise
        duration_seconds = [Math]::Round($elapsed, 3)
        mean_cpu_one_core_percent = [Math]::Round(($process.TotalProcessorTime.TotalSeconds - $cpuStart) / $elapsed * 100, 3)
        samples = $samples
    }
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Report))
    $result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Report -Encoding utf8
    [pscustomobject]@{
        ProcessId = $process.Id
        PrivateWorkingSetPeakMiB = [Math]::Round(($samples | Measure-Object private_working_set -Maximum).Maximum / 1MB, 2)
        TotalWorkingSetPeakMiB = [Math]::Round(($samples | Measure-Object working_set -Maximum).Maximum / 1MB, 2)
        PrivateCommitPeakMiB = [Math]::Round(($samples | Measure-Object private_commit -Maximum).Maximum / 1MB, 2)
        MeanCpuOneCorePercent = $result.mean_cpu_one_core_percent
        Report = $Report
    } | Format-List
} finally {
    if ($Exercise) { [void][WinDockLiveProbe]::SetCursorPos($savedCursor.X, $savedCursor.Y) }
    $process.Dispose()
}
