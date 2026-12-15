param(
    [string]$Report = '',
    [ValidateSet('release', 'debug', 'portable')][string]$Preset = 'release'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\taskbar-autohide.json' }
$Report = [IO.Path]::GetFullPath($Report)
$profile = New-DockTestProfile $exe $Report

Add-Type @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
public static class TaskbarAutoHideProbe {
    public delegate bool Enumerator(IntPtr window, IntPtr parameter);
    public delegate bool MonitorEnumerator(IntPtr monitor, IntPtr dc, IntPtr bounds, IntPtr parameter);
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct Message {
        public IntPtr Window; public uint Id; public UIntPtr Wparam; public IntPtr Lparam;
        public uint Time; public Point Position; public uint Private;
    }
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] public struct MonitorInfo {
        public int Size; public Rect Bounds, Work; public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string Device;
    }
    public struct Display { public IntPtr Handle; public MonitorInfo Info; }
    [StructLayout(LayoutKind.Sequential)] public struct AppBarData {
        public uint Size; public IntPtr Window; public uint Callback, Edge; public Rect Bounds; public IntPtr Parameter;
    }
    [StructLayout(LayoutKind.Sequential)] struct MouseInput { public int X, Y; public uint Data, Flags, Time; public UIntPtr Extra; }
    [StructLayout(LayoutKind.Explicit, Size=40)] struct Input {
        [FieldOffset(0)] public uint Type; [FieldOffset(8)] public MouseInput Mouse;
    }
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator callback, IntPtr parameter);
    [DllImport("user32.dll")] static extern bool EnumDisplayMonitors(IntPtr dc, IntPtr clip, MonitorEnumerator callback, IntPtr parameter);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int count);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool DestroyWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr CreateWindowEx(uint extended, string type, string title, uint style,
        int x, int y, int width, int height, IntPtr owner, IntPtr menu, IntPtr instance, IntPtr parameter);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string type, string title);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll")] static extern uint SendInput(uint count, Input[] input, int size);
    [DllImport("user32.dll")] static extern int GetMessage(out Message message, IntPtr window, uint first, uint last);
    [DllImport("user32.dll")] static extern bool TranslateMessage(ref Message message);
    [DllImport("user32.dll")] static extern IntPtr DispatchMessage(ref Message message);
    [DllImport("user32.dll")] static extern bool PostThreadMessage(uint thread, uint message, UIntPtr wparam, IntPtr lparam);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    [DllImport("shell32.dll")] static extern UIntPtr SHAppBarMessage(uint message, ref AppBarData data);
    public static IntPtr[] Windows(int process, string type) {
        var windows = new List<IntPtr>();
        EnumWindows((window, parameter) => {
            uint owner; GetWindowThreadProcessId(window, out owner);
            var name = new StringBuilder(128); GetClassName(window, name, name.Capacity);
            if (owner == process && name.ToString() == type) windows.Add(window);
            return true;
        }, IntPtr.Zero);
        return windows.ToArray();
    }
    public static Display[] Displays() {
        var displays = new List<Display>();
        EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (monitor, dc, bounds, parameter) => {
            var info = new MonitorInfo { Size = Marshal.SizeOf(typeof(MonitorInfo)) };
            if (!GetMonitorInfo(monitor, ref info)) throw new Exception("Monitor query failed.");
            displays.Add(new Display { Handle = monitor, Info = info }); return true;
        }, IntPtr.Zero);
        return displays.ToArray();
    }
    public static uint TaskbarState() {
        var data = new AppBarData { Size = (uint)Marshal.SizeOf(typeof(AppBarData)) };
        return (uint)SHAppBarMessage(4, ref data).ToUInt64();
    }
    public static void SetTaskbarState(uint state) {
        var data = new AppBarData { Size = (uint)Marshal.SizeOf(typeof(AppBarData)), Parameter = new IntPtr(state) };
        SHAppBarMessage(10, ref data);
    }
    public static IntPtr BottomTaskbar(Rect monitor) {
        var data = new AppBarData { Size = (uint)Marshal.SizeOf(typeof(AppBarData)), Edge = 3, Bounds = monitor };
        return new IntPtr(unchecked((long)SHAppBarMessage(11, ref data).ToUInt64()));
    }
    public static IntPtr PrimaryTaskbar() { return FindWindow("Shell_TrayWnd", null); }
    public static string ClassName(IntPtr window) {
        var name = new StringBuilder(128); GetClassName(window, name, name.Capacity); return name.ToString();
    }
    public static Point Cursor() {
        Point position;
        if (!GetCursorPos(out position)) throw new Exception("Pointer query failed.");
        return position;
    }
    public static void Move(int x, int y) {
        int left = GetSystemMetrics(76), top = GetSystemMetrics(77), width = GetSystemMetrics(78), height = GetSystemMetrics(79);
        var input = new Input { Mouse = new MouseInput {
            X = (int)Math.Round((x - left + 0.5) * 65536.0 / width),
            Y = (int)Math.Round((y - top + 0.5) * 65536.0 / height), Flags = 0xc001
        }};
        if (SendInput(1, new[] { input }, Marshal.SizeOf(typeof(Input))) != 1) throw new Exception("Mouse input failed.");
    }
    public static void Click() {
        var input = new[] {
            new Input { Mouse = new MouseInput { Flags = 2 } },
            new Input { Mouse = new MouseInput { Flags = 4 } }
        };
        if (SendInput(2, input, Marshal.SizeOf(typeof(Input))) != 2) throw new Exception("Mouse click failed.");
    }
    public sealed class Fixture : IDisposable {
        readonly Thread thread;
        readonly ManualResetEventSlim ready = new ManualResetEventSlim();
        uint threadId;
        public IntPtr Window { get; private set; }
        public Fixture(int x, int y, int width, int height, bool topmost) {
            thread = new Thread(() => {
                threadId = GetCurrentThreadId();
                SetThreadDpiAwarenessContext(new IntPtr(-4));
                Window = CreateWindowEx(topmost ? 0x88u : 0u, "STATIC", "Nuvio taskbar test", 0x90000000,
                    x, y, width, height, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
                ready.Set();
                if (Window == IntPtr.Zero) return;
                Message message;
                while (GetMessage(out message, IntPtr.Zero, 0, 0) > 0) {
                    TranslateMessage(ref message); DispatchMessage(ref message);
                }
                DestroyWindow(Window);
            });
            thread.IsBackground = true;
            thread.Start(); ready.Wait();
        }
        public void Dispose() {
            if (thread.IsAlive) {
                PostThreadMessage(threadId, 0x12, UIntPtr.Zero, IntPtr.Zero);
                if (!thread.Join(5000)) throw new Exception("Test fixture did not close.");
            }
            ready.Dispose();
        }
    }
}
'@

function Send-TaskbarMessage($Window, [uint32]$Message, [long]$Wparam = 0, [long]$Lparam = 0) {
    [TaskbarAutoHideProbe]::SendMessage($Window, $Message, [IntPtr]$Wparam, [IntPtr]$Lparam)
}
function Assert-TaskbarCondition($Condition, [string]$Failure) {
    if (!$Condition) { throw $Failure }
    $script:checks++
}
function Get-TaskbarDockState {
    (Send-TaskbarMessage $script:main 0x8031).ToInt32()
}
function Test-TaskbarExpanded {
    $bounds = [TaskbarAutoHideProbe+Rect]::new()
    if (![TaskbarAutoHideProbe]::GetWindowRect($script:taskbar, [ref]$bounds)) { throw 'Taskbar rectangle query failed.' }
    $threshold = [Math]::Max(3, [int][Math]::Round(3 * [TaskbarAutoHideProbe]::GetDpiForWindow($script:taskbar) / 96.0))
    [TaskbarAutoHideProbe]::IsWindowVisible($script:taskbar) -and $bounds.Top -lt $script:monitor.Bottom - $threshold
}
function Wait-TaskbarHidden {
    [TaskbarAutoHideProbe]::Move($script:centerX, $script:interiorY)
    try {
        Wait-DockTestState { !(Test-TaskbarExpanded) -and ((Get-TaskbarDockState) -band 48) -eq 48 } 'Both bars failed to hide.' 15000
    } catch {
        $active = [TaskbarAutoHideProbe]::ClassName([TaskbarAutoHideProbe]::GetForegroundWindow())
        throw "Hide timeout after $($script:readings.Count) readings. Dock state $(Get-TaskbarDockState), taskbar expanded $(Test-TaskbarExpanded), foreground $active."
    }
}
function Activate-TaskbarFixture {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        [void][TaskbarAutoHideProbe]::SetForegroundWindow($script:fixture)
        [TaskbarAutoHideProbe]::Move($script:centerX, $script:interiorY)
        [TaskbarAutoHideProbe]::Click()
        Start-Sleep -Milliseconds 150
        if ([TaskbarAutoHideProbe]::GetForegroundWindow() -eq $script:fixture) { return }
    } while ($clock.ElapsedMilliseconds -lt 5000)
    $active = [TaskbarAutoHideProbe]::ClassName([TaskbarAutoHideProbe]::GetForegroundWindow())
    throw "Focus fixture did not receive focus. Active window class $active."
}
function Measure-TaskbarInteraction([string]$Name, [int]$X, [int]$Y, [bool]$Expanded, [bool]$DockHidden, $Display = $script:primary) {
    $dockBounds = [TaskbarAutoHideProbe+Rect]::new()
    [void][TaskbarAutoHideProbe]::GetWindowRect($script:main, [ref]$dockBounds)
    $trace = [Collections.Generic.List[object]]::new()
    [TaskbarAutoHideProbe]::Move($X, $Y)
    try {
        Wait-DockTestState {
            $position = [TaskbarAutoHideProbe]::Cursor()
            $position.X -eq $X -and $position.Y -eq $Y
        } "Pointer missed the requested location for $Name."
    } catch {
        $position = [TaskbarAutoHideProbe]::Cursor()
        throw "Pointer missed $X,$Y for $Name. Actual location $($position.X),$($position.Y)."
    }
    $pointer = [TaskbarAutoHideProbe]::Cursor()
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $overlaps = 0
    $expandedSamples = 0
    $samples = 0
    $interference = $false
    do {
        $state = Get-TaskbarDockState
        $actualExpanded = Test-TaskbarExpanded
        $actualHidden = [bool]($state -band 32)
        $actualDisplay = [TaskbarAutoHideProbe]::MonitorFromWindow($script:main, 2)
        if ($actualExpanded) { $expandedSamples++ }
        if ($actualExpanded -and !$actualHidden -and $actualDisplay -eq $script:primary.Handle) { $overlaps++ }
        $samples++
        $barBounds = [TaskbarAutoHideProbe+Rect]::new()
        [void][TaskbarAutoHideProbe]::GetWindowRect($script:taskbar, [ref]$barBounds)
        $trace.Add([pscustomobject]@{ ms = $clock.ElapsedMilliseconds; state = $state; taskbar_top = $barBounds.Top
            taskbar_visible = [TaskbarAutoHideProbe]::IsWindowVisible($script:taskbar)
            cursor = [TaskbarAutoHideProbe]::Cursor()
            hit = [TaskbarAutoHideProbe]::ClassName([TaskbarAutoHideProbe]::WindowFromPoint($pointer)) })
        $position = [TaskbarAutoHideProbe]::Cursor()
        if ($position.X -ne $X -or $position.Y -ne $Y) { $interference = $true }
        Start-Sleep -Milliseconds 15
    } while ($clock.ElapsedMilliseconds -lt 1200)
    $focused = [TaskbarAutoHideProbe]::GetForegroundWindow() -eq $script:fixture
    $passed = $actualExpanded -eq $Expanded -and ($Expanded -or !$expandedSamples) -and $actualHidden -eq $DockHidden -and
        $actualDisplay -eq $Display.Handle -and $focused -and $overlaps -eq 0 -and !$interference
    $script:readings.Add([pscustomobject]@{
        follow = $script:follow; name = $Name; passed = $passed; taskbar_expanded = $actualExpanded
        dock_hidden = $actualHidden; focused = $focused; overlaps = $overlaps; samples = $samples; pointer_interference = $interference
        expanded_samples = $expandedSamples; dock_bounds = $dockBounds; trace = $trace.ToArray()
    })
    Assert-TaskbarCondition $passed "Interaction failed for $Name. Taskbar expanded=$actualExpanded ($expandedSamples samples), Dock hidden=$actualHidden, overlaps=$overlaps, pointer interference=$interference."
}
function Get-TaskbarTriggers {
    [TaskbarAutoHideProbe]::Windows($script:process.Id, 'Nuvio.DockEdgeTrigger')
}
function Click-TaskbarSetting([int]$Id) {
    $control = [TaskbarAutoHideProbe]::GetDlgItem($script:panel, $Id)
    Assert-TaskbarCondition ($control -ne [IntPtr]::Zero) "Missing settings control $Id."
    [void](Send-TaskbarMessage $control 0xf5)
}
function Open-TaskbarSettings([int]$Page) {
    [void](Send-TaskbarMessage $script:main 0x111 12)
    Wait-DockTestState {
        $windows = [TaskbarAutoHideProbe]::Windows($script:process.Id, 'WinDock.Settings')
        if ($windows.Length) { $script:panel = $windows[0]; return $true }
        $false
    } 'Settings failed to open.'
    Click-TaskbarSetting $Page
}
function Close-TaskbarSettings {
    [void](Send-TaskbarMessage $script:panel 0x10)
    $script:panel = [IntPtr]::Zero
    Activate-TaskbarFixture
}
function Start-TaskbarDock {
    $script:process = Start-DockTestProcess $exe $profile
    Wait-DockTestState {
        $windows = [TaskbarAutoHideProbe]::Windows($script:process.Id, 'WinDock.VisualPrototype')
        if ($windows.Length) { $script:main = $windows[0]; return $true }
        $false
    } 'Dock failed to start.'
    Activate-TaskbarFixture
    Wait-DockTestState { [TaskbarAutoHideProbe]::BottomTaskbar($monitor) -eq $taskbar } 'Primary taskbar must be bottom-aligned for this test.'
    Wait-TaskbarHidden
}
function Stop-TaskbarDock {
    [void][TaskbarAutoHideProbe]::PostMessage($script:main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Assert-TaskbarCondition ($script:process.WaitForExit(5000)) 'Dock failed to close normally.'
    Assert-TaskbarCondition ($script:process.ExitCode -eq 0) 'Dock exited with an error.'
    Assert-TaskbarCondition ([TaskbarAutoHideProbe]::TaskbarState() -eq $originalTaskbarState) 'Dock did not restore the Windows taskbar setting.'
    $script:main = [IntPtr]::Zero
}
function Test-TaskbarStartMenu {
    $script:startMenuOpened = $true
    [TaskbarAutoHideProbe]::keybd_event(0x5b, 0, 0, [UIntPtr]::Zero)
    [TaskbarAutoHideProbe]::keybd_event(0x5b, 0, 2, [UIntPtr]::Zero)
    Wait-DockTestState { (Test-TaskbarExpanded) -and ((Get-TaskbarDockState) -band 32) } 'Win key did not yield the Dock to the system taskbar.'
    Assert-TaskbarCondition ([bool]((Get-TaskbarDockState) -band 32)) 'Dock covered the taskbar after the Win key.'
    [TaskbarAutoHideProbe]::keybd_event(0x1b, 0, 0, [UIntPtr]::Zero)
    [TaskbarAutoHideProbe]::keybd_event(0x1b, 0, 2, [UIntPtr]::Zero)
    Activate-TaskbarFixture
    $script:startMenuOpened = $false
}

$dpiContext = [TaskbarAutoHideProbe]::SetThreadDpiAwarenessContext([IntPtr]::new(-4))
$cursor = [TaskbarAutoHideProbe+Point]::new()
[void][TaskbarAutoHideProbe]::GetCursorPos([ref]$cursor)
$foreground = [TaskbarAutoHideProbe]::GetForegroundWindow()
$originalTaskbarState = [TaskbarAutoHideProbe]::TaskbarState()
$process = $null
$focusFixtureOwner = $fullscreenFixtureOwner = $null
$main = $panel = $fixture = $fullscreenFixture = [IntPtr]::Zero
$startMenuOpened = $false
$checks = 0
$completed = $false
$readings = [Collections.Generic.List[object]]::new()
try {
    $displays = @([TaskbarAutoHideProbe]::Displays())
    $primary = @($displays | Where-Object { $_.Info.Flags -band 1 })[0]
    $monitor = $primary.Info.Bounds
    $centerX = [int](($monitor.Left + $monitor.Right) / 2)
    $interiorY = [int](($monitor.Top + $monitor.Bottom) / 2)
    $taskbar = [TaskbarAutoHideProbe]::PrimaryTaskbar()
    Assert-TaskbarCondition ($taskbar -ne [IntPtr]::Zero) 'Windows taskbar is unavailable.'
    $focusFixtureOwner = [TaskbarAutoHideProbe+Fixture]::new($centerX - 50, $interiorY - 40, 100, 80, $true)
    $fixture = $focusFixtureOwner.Window
    Assert-TaskbarCondition ($fixture -ne [IntPtr]::Zero) 'Focus fixture creation failed.'
    foreach ($follow in @(1, 0)) {
        [TaskbarAutoHideProbe]::Move($centerX, $interiorY)
        $config = Join-Path $profile 'prototype.ini'
        [IO.File]::WriteAllText($config, "[Dock]`r`nLanguage=0`r`nAutoHide=1`r`nHideWindowsTaskbar=1`r`nFollowMouseMonitor=$follow`r`nShowStatusBar=1`r`nAvoidFullscreen=1`r`nShowTrayIcon=1`r`nMonitor=$($primary.Info.Device)`r`n", [Text.Encoding]::Unicode)
        Start-TaskbarDock
        Measure-TaskbarInteraction 'central reveal' $centerX ($monitor.Bottom - 1) $false $false
        Measure-TaskbarInteraction 'move along bottom to left' ($monitor.Left + 10) ($monitor.Bottom - 1) $true $true
        Measure-TaskbarInteraction 'center while taskbar expanded' $centerX ($monitor.Bottom - 1) $true $true
        Measure-TaskbarInteraction 'taskbar content' $centerX ($monitor.Bottom - 24) $true $true
        [void][TaskbarAutoHideProbe]::PostMessage($main, 0x312, [IntPtr]::new(0x5749), [IntPtr]::new(0x440003))
        Start-Sleep -Milliseconds 200
        Assert-TaskbarCondition ([bool]((Get-TaskbarDockState) -band 32)) 'Dock shortcut covered the expanded taskbar.'
        Wait-TaskbarHidden
        Measure-TaskbarInteraction 'central rearm' $centerX ($monitor.Bottom - 1) $false $false
        Measure-TaskbarInteraction 'move along bottom to right' ($monitor.Right - 10) ($monitor.Bottom - 1) $true $true
        Wait-TaskbarHidden
        Measure-TaskbarInteraction 'right from hidden' ($monitor.Right - 10) ($monitor.Bottom - 1) $true $true
        Wait-TaskbarHidden

        if ($follow) {
            $triggers = @(Get-TaskbarTriggers)
            Assert-TaskbarCondition ($triggers.Count -gt 0) 'No shared-edge trigger was created.'
            Open-TaskbarSettings 200
            Click-TaskbarSetting 213
            Assert-TaskbarCondition (@(Get-TaskbarTriggers).Count -eq 0) 'Disabling auto-hide left edge triggers behind.'
            Click-TaskbarSetting 213
            Assert-TaskbarCondition (@(Get-TaskbarTriggers).Count -eq $triggers.Count) 'Re-enabling auto-hide lost edge triggers.'
            Click-TaskbarSetting 205
            Click-TaskbarSetting 300
            Assert-TaskbarCondition (@(Get-TaskbarTriggers).Count -eq 0) 'Disabling display following left remote triggers behind.'
            Click-TaskbarSetting 300
            Close-TaskbarSettings
            Wait-TaskbarHidden
            $triggers = @(Get-TaskbarTriggers | Sort-Object)
            [void](Send-TaskbarMessage $main 0x1a)
            Start-Sleep -Milliseconds 400
            Assert-TaskbarCondition ((@(Get-TaskbarTriggers | Sort-Object) -join ',') -eq ($triggers -join ',')) 'Settings refresh replaced a persistent trigger.'
            [void](Send-TaskbarMessage $main ([TaskbarAutoHideProbe]::RegisterWindowMessage('TaskbarCreated')))
            Start-Sleep -Milliseconds 500
            Activate-TaskbarFixture
            Wait-TaskbarHidden
            Measure-TaskbarInteraction 'TaskbarCreated recovery' $centerX ($monitor.Bottom - 1) $false $false
            Wait-TaskbarHidden

            $fullscreenFixtureOwner = [TaskbarAutoHideProbe+Fixture]::new($monitor.Left, $monitor.Top,
                $monitor.Right - $monitor.Left, $monitor.Bottom - $monitor.Top, $false)
            $fullscreenFixture = $fullscreenFixtureOwner.Window
            Assert-TaskbarCondition ($fullscreenFixture -ne [IntPtr]::Zero) 'Fullscreen fixture creation failed.'
            [void][TaskbarAutoHideProbe]::SetForegroundWindow($fullscreenFixture)
            Wait-DockTestState { ![TaskbarAutoHideProbe]::IsWindowVisible($main) } 'Dock remained visible over fullscreen.'
            foreach ($trigger in @(Get-TaskbarTriggers)) {
                if ([TaskbarAutoHideProbe]::MonitorFromWindow($trigger, 2) -eq $primary.Handle) {
                    Assert-TaskbarCondition (![TaskbarAutoHideProbe]::IsWindowVisible($trigger)) 'Fullscreen left its edge trigger visible.'
                }
            }
            $fullscreenFixtureOwner.Dispose()
            $fullscreenFixtureOwner = $null
            $fullscreenFixture = [IntPtr]::Zero
            [void][TaskbarAutoHideProbe]::SetForegroundWindow($fixture)
            Wait-DockTestState { [TaskbarAutoHideProbe]::IsWindowVisible($main) } 'Dock failed to return after fullscreen.'
            Wait-TaskbarHidden
            Measure-TaskbarInteraction 'fullscreen recovery' $centerX ($monitor.Bottom - 1) $false $false

            Test-TaskbarStartMenu

            foreach ($cycle in 1..3) {
                foreach ($other in @($displays | Where-Object { $_.Handle -ne $primary.Handle })) {
                    Wait-TaskbarHidden
                    Measure-TaskbarInteraction "display round trip $cycle outward" ([int](($other.Info.Bounds.Left + $other.Info.Bounds.Right) / 2)) ($other.Info.Bounds.Bottom - 1) $false $false $other
                    Wait-TaskbarHidden
                    Measure-TaskbarInteraction "display round trip $cycle return" $centerX ($monitor.Bottom - 1) $false $false
                    Assert-TaskbarCondition ((@(Get-TaskbarTriggers | Sort-Object) -join ',') -eq ($triggers -join ',')) 'Display migration replaced a persistent trigger.'
                }
            }
        }

        Open-TaskbarSettings 200
        Click-TaskbarSetting 420
        Close-TaskbarSettings
        Wait-TaskbarHidden
        $strips = @(Get-TaskbarTriggers | Where-Object { [TaskbarAutoHideProbe]::MonitorFromWindow($_, 2) -eq $primary.Handle })
        Assert-TaskbarCondition ($strips.Count -eq 1) 'Dock only needs one primary trigger.'
        $bounds = [TaskbarAutoHideProbe+Rect]::new()
        [void][TaskbarAutoHideProbe]::GetWindowRect($strips[0], [ref]$bounds)
        Assert-TaskbarCondition ($bounds.Left -eq $monitor.Left -and $bounds.Right -eq $monitor.Right -and
            $bounds.Bottom -eq $monitor.Bottom) 'Dock only did not cover the entire physical edge.'
        Measure-TaskbarInteraction 'Dock only left corner' $monitor.Left ($monitor.Bottom - 1) $false $false
        Measure-TaskbarInteraction 'Dock only slide to center' $centerX ($monitor.Bottom - 1) $false $false
        Measure-TaskbarInteraction 'Dock only slide to right' ($monitor.Right - 1) ($monitor.Bottom - 1) $false $false
        Wait-TaskbarHidden
        Measure-TaskbarInteraction 'Dock only right corner' ($monitor.Right - 1) ($monitor.Bottom - 1) $false $false
        Test-TaskbarStartMenu
        Wait-TaskbarHidden
        [void](Send-TaskbarMessage $main ([TaskbarAutoHideProbe]::RegisterWindowMessage('TaskbarCreated')))
        Start-Sleep -Milliseconds 500
        Activate-TaskbarFixture
        Wait-TaskbarHidden
        Measure-TaskbarInteraction 'Dock only center' $centerX ($monitor.Bottom - 1) $false $false
        foreach ($other in @($displays | Where-Object { $_.Handle -ne $primary.Handle })) {
            Wait-TaskbarHidden
            $destination = if ($follow) { $other } else { $primary }
            Measure-TaskbarInteraction 'Dock only secondary corner' ($other.Info.Bounds.Left + 5) ($other.Info.Bounds.Bottom - 1) $false $false $destination
            Wait-TaskbarHidden
            Measure-TaskbarInteraction 'Dock only primary return' ($monitor.Left + 5) ($monitor.Bottom - 1) $false $false
        }
        Wait-TaskbarHidden
        Stop-TaskbarDock
        Start-TaskbarDock
        Measure-TaskbarInteraction 'Dock only after restart' ($monitor.Right - 10) ($monitor.Bottom - 1) $false $false
        Open-TaskbarSettings 200
        Click-TaskbarSetting 213
        Close-TaskbarSettings
        Wait-DockTestState { !(Test-TaskbarExpanded) -and !((Get-TaskbarDockState) -band 48) } 'Dock did not stay visible.'
        Measure-TaskbarInteraction 'Dock only with persistent Dock' ($monitor.Left + 10) ($monitor.Bottom - 1) $false $false
        Open-TaskbarSettings 200
        Click-TaskbarSetting 213
        Click-TaskbarSetting 245
        Assert-TaskbarCondition ([TaskbarAutoHideProbe]::TaskbarState() -eq $originalTaskbarState) 'Disabling taskbar auto-hide did not restore Windows settings.'
        if (!($originalTaskbarState -band 1)) {
            Wait-DockTestState { @(Get-TaskbarTriggers).Count -eq 0 } 'Disabling taskbar auto-hide left a full-width trigger.'
        }
        Click-TaskbarSetting 245
        Close-TaskbarSettings
        Wait-TaskbarHidden
        Assert-TaskbarCondition ([bool]([TaskbarAutoHideProbe]::TaskbarState() -band 1)) 'Taskbar did not resume auto-hide after the pointer left the edge.'
        Measure-TaskbarInteraction 'Dock only after re-enable' ($monitor.Left + 10) ($monitor.Bottom - 1) $false $false
        Open-TaskbarSettings 200
        Click-TaskbarSetting 419
        Close-TaskbarSettings
        Wait-TaskbarHidden
        Measure-TaskbarInteraction 'split restored' ($monitor.Right - 10) ($monitor.Bottom - 1) $true $true
        Wait-TaskbarHidden
        Stop-TaskbarDock
    }
    $completed = $true
} finally {
    if ($startMenuOpened) {
        [TaskbarAutoHideProbe]::keybd_event(0x1b, 0, 0, [UIntPtr]::Zero)
        [TaskbarAutoHideProbe]::keybd_event(0x1b, 0, 2, [UIntPtr]::Zero)
    }
    if ($fullscreenFixtureOwner) { $fullscreenFixtureOwner.Dispose() }
    if ($panel -ne [IntPtr]::Zero) { [void](Send-TaskbarMessage $panel 0x10) }
    if ($process -and !$process.HasExited) {
        [void][TaskbarAutoHideProbe]::PostMessage($main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
        if (!$process.WaitForExit(5000)) { Stop-Process -Id $process.Id -Force; $process.WaitForExit() }
    }
    if ($focusFixtureOwner) { $focusFixtureOwner.Dispose() }
    if ([TaskbarAutoHideProbe]::TaskbarState() -ne $originalTaskbarState) { [TaskbarAutoHideProbe]::SetTaskbarState($originalTaskbarState) }
    [TaskbarAutoHideProbe]::Move($cursor.X, $cursor.Y)
    [void][TaskbarAutoHideProbe]::SetForegroundWindow($foreground)
    if ($dpiContext -ne [IntPtr]::Zero) { [void][TaskbarAutoHideProbe]::SetThreadDpiAwarenessContext($dpiContext) }
    $restored = [TaskbarAutoHideProbe]::TaskbarState()
    [pscustomobject]@{
        passed = $completed; checks = $checks; original_taskbar_state = $originalTaskbarState; restored_taskbar_state = $restored
        profile = $profile; readings = $readings.ToArray()
    } | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $Report -Encoding utf8
    if ($restored -ne $originalTaskbarState) { throw 'Taskbar setting restoration failed.' }
}
Write-Output "Passed $checks checks. Report saved to $Report"
