param([string]$Report = '', [switch]$IndexedFixture, [switch]$ClipboardFixture, [switch]$ClipboardOnly,
    [ValidateSet('release','debug')][string]$Preset = 'release', [switch]$HotkeysOnly)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\quick-search\verification.json' }
$profile = New-DockTestProfile $exe $Report
$outputFolder = Split-Path -Parent ([IO.Path]::GetFullPath($Report))
[void][IO.Directory]::CreateDirectory($outputFolder)
$fixtureFolder = Join-Path $profile 'fixture'
[void][IO.Directory]::CreateDirectory($fixtureFolder)

Add-Type -AssemblyName System.Drawing
if ($ClipboardFixture) { Add-Type -AssemblyName System.Windows.Forms }
Add-Type -ReferencedAssemblies System.Drawing @'
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Drawing;
using System.Drawing.Imaging;
public static class QuickSearchProbe {
    public delegate bool Enumerator(IntPtr window, IntPtr parameter);
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct MonitorInfo { public uint Size; public Rect Monitor, Work; public uint Flags; }
    [StructLayout(LayoutKind.Sequential)] struct GuiThreadInfo {
        public uint Size, Flags;
        public IntPtr Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public Rect CaretBounds;
    }
    [StructLayout(LayoutKind.Sequential)] struct Mouse { public int x, y; public uint data, flags, time; public UIntPtr extra; }
    [StructLayout(LayoutKind.Sequential)] struct Key { public ushort vk, scan; public uint flags, time; public UIntPtr extra; }
    [StructLayout(LayoutKind.Explicit)] struct Union { [FieldOffset(0)] public Mouse mouse; [FieldOffset(0)] public Key key; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint type; public Union data; }
    [DllImport("user32.dll")] static extern uint SendInput(uint count, Input[] inputs, int size);
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator callback, IntPtr parameter);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int size);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, string text);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] public static extern IntPtr SendText(IntPtr window, uint message, IntPtr wparam, string text);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] static extern IntPtr ReadText(IntPtr window, uint message, IntPtr wparam, StringBuilder text);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo info);
    [DllImport("user32.dll", EntryPoint="SendMessageW")] static extern IntPtr SendRect(IntPtr window, uint message, IntPtr wparam, out Rect rect);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll", EntryPoint="GetDlgItem")] static extern IntPtr NativeGetDlgItem(IntPtr window, int id);
    public static IntPtr GetDlgItem(IntPtr window, int id) {
        var control = NativeGetDlgItem(window, id);
        if (control != IntPtr.Zero) return control;
        var viewport = NativeGetDlgItem(window, 367);
        return viewport == IntPtr.Zero ? IntPtr.Zero : NativeGetDlgItem(viewport, id);
    }
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll")] public static extern bool RegisterHotKey(IntPtr window, int id, uint modifiers, uint key);
    [DllImport("user32.dll")] public static extern bool UnregisterHotKey(IntPtr window, int id);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr window, string name);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process, uint flags);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr window, StringBuilder text, int size);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileString(string section, string key, string value, string file);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section, string key, int fallback, string file);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, out Rect rect);
    public static Rect Bounds(IntPtr window) {
        Rect rect;
        if (!GetWindowRect(window, out rect)) throw new System.ComponentModel.Win32Exception();
        return rect;
    }
    public static Rect WorkArea(IntPtr window) {
        var info = new MonitorInfo { Size = (uint)Marshal.SizeOf(typeof(MonitorInfo)) };
        if (!GetMonitorInfo(MonitorFromWindow(window, 2), ref info)) throw new System.ComponentModel.Win32Exception();
        return info.Work;
    }
    [DllImport("user32.dll")] static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] static extern int GetWindowRgn(IntPtr window, IntPtr region);
    [DllImport("gdi32.dll")] static extern IntPtr CreateRectRgn(int left, int top, int right, int bottom);
    [DllImport("gdi32.dll")] static extern bool PtInRegion(IntPtr region, int x, int y);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr objectHandle);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern bool RedrawWindow(IntPtr window, IntPtr rect, IntPtr region, uint flags);
    public static IntPtr Find(int process, string cls) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((window, ignored) => {
            uint id; GetWindowThreadProcessId(window, out id);
            var name = new StringBuilder(128); GetClassName(window, name, name.Capacity);
            if (id == process && name.ToString() == cls) { result = window; return false; }
            return true;
        }, IntPtr.Zero);
        return result;
    }
    public static string Text(IntPtr window) { var value = new StringBuilder(4096); GetWindowText(window, value, value.Capacity); return value.ToString(); }
    public static double MeasureInputToPaint(IntPtr window, IntPtr edit, string query) {
        // Keep PowerShell scheduling and the clipboard readiness check outside the timed interval.
        var clock = System.Diagnostics.Stopwatch.StartNew();
        if (SendText(edit, 0x000c, IntPtr.Zero, query) == IntPtr.Zero ||
            !RedrawWindow(window, IntPtr.Zero, IntPtr.Zero, 0x181)) {
            throw new InvalidOperationException("Could not update and repaint the search window.");
        }
        return clock.Elapsed.TotalMilliseconds;
    }
    public static string EditText(IntPtr window) {
        // GetWindowText cannot retrieve the content of another process's edit control.
        int length = SendMessage(window, 0x000e, IntPtr.Zero, IntPtr.Zero).ToInt32();
        var value = new StringBuilder(length + 1);
        ReadText(window, 0x000d, new IntPtr(value.Capacity), value);
        return value.ToString();
    }
    public static string ListItemText(IntPtr window, int index) {
        var item = new IntPtr(index);
        int length = SendMessage(window, 0x018a, item, IntPtr.Zero).ToInt32();
        if (length < 0) return string.Empty;
        var value = new StringBuilder(length + 1);
        return ReadText(window, 0x0189, item, value).ToInt32() < 0 ? string.Empty : value.ToString();
    }
    public static IntPtr FocusedWindow() {
        var info = new GuiThreadInfo { Size = (uint)Marshal.SizeOf(typeof(GuiThreadInfo)) };
        return GetGUIThreadInfo(0, ref info) ? info.Focus : IntPtr.Zero;
    }
    public static Rect ItemRect(IntPtr list, int index) {
        Rect rect;
        if (SendRect(list, 0x0198, new IntPtr(index), out rect).ToInt64() == -1) throw new Exception("Cannot get result bounds");
        return rect;
    }
    public static IntPtr ItemPoint(IntPtr list, int index) {
        Rect rect = ItemRect(list, index);
        return PackPoint(new Point { X = rect.Left + 20, Y = (rect.Top + rect.Bottom) / 2 });
    }
    static IntPtr PackPoint(Point point) { return new IntPtr((point.X & 0xffff) | ((point.Y & 0xffff) << 16)); }
    public static void ClickMenuItem(IntPtr menu, int index, int count) {
        IntPtr previous = SetThreadDpiAwarenessContext(new IntPtr(-4));
        Point cursor;
        if (!GetCursorPos(out cursor)) throw new Exception("Cannot read cursor position");
        try {
            Rect rect;
            if (!GetWindowRect(menu, out rect) || !SetCursorPos((rect.Left + rect.Right) / 2,
                rect.Top + (rect.Bottom - rect.Top) * (2 * index + 1) / (2 * count)))
                throw new Exception("Cannot position cursor over clipboard menu item");
            var inputs = new[] {
                new Input { type=0, data=new Union { mouse=new Mouse { flags=2 } } },
                new Input { type=0, data=new Union { mouse=new Mouse { flags=4 } } }
            };
            if (SendInput((uint)inputs.Length, inputs, Marshal.SizeOf(typeof(Input))) != inputs.Length) throw new Exception("Mouse click failed");
        } finally {
            SetCursorPos(cursor.X, cursor.Y);
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static double WidthDip(IntPtr window) {
        IntPtr previous = SetThreadDpiAwarenessContext(new IntPtr(-4));
        try { Rect rect; GetWindowRect(window, out rect); return (rect.Right-rect.Left)*96.0/GetDpiForWindow(window); }
        finally { if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous); }
    }
    public static Rect ChildBounds(IntPtr parent, IntPtr child) {
        IntPtr previous = SetThreadDpiAwarenessContext(new IntPtr(-4));
        try {
            Rect outer, inner;
            if (!GetWindowRect(parent, out outer) || !GetWindowRect(child, out inner)) throw new Exception("Cannot get child bounds");
            return new Rect { Left=inner.Left-outer.Left, Top=inner.Top-outer.Top,
                Right=inner.Right-outer.Left, Bottom=inner.Bottom-outer.Top };
        } finally { if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous); }
    }
    public static bool HasFloatingSearchShape(IntPtr window) {
        IntPtr previous = SetThreadDpiAwarenessContext(new IntPtr(-4));
        IntPtr region = CreateRectRgn(0, 0, 0, 0);
        try {
            Rect client;
            GetClientRect(window, out client);
            double scale = GetDpiForWindow(window) / 96.0;
            int center = (int)Math.Round(24 * scale);
            int lastButton = client.Right - (int)Math.Round(36 * scale);
            int buttonGap = client.Right - (int)Math.Round(62 * scale);
            return GetWindowRgn(window, region) == 3 &&
                !PtInRegion(region, 0, center) && PtInRegion(region, client.Right / 2, center) &&
                PtInRegion(region, lastButton, center) && !PtInRegion(region, buttonGap, center);
        } finally {
            DeleteObject(region);
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static void Keys(params ushort[] keys) {
        var inputs = new List<Input>();
        foreach (var key in keys) inputs.Add(new Input { type=1, data=new Union { key=new Key { vk=key } } });
        for (int i=keys.Length-1;i>=0;i--) inputs.Add(new Input { type=1, data=new Union { key=new Key { vk=keys[i], flags=2 } } });
        if (SendInput((uint)inputs.Count, inputs.ToArray(), Marshal.SizeOf(typeof(Input))) != inputs.Count) throw new Exception("SendInput failed");
    }
    public static void Capture(IntPtr window, string file) {
        IntPtr previous = SetThreadDpiAwarenessContext(new IntPtr(-4));
        try {
            Rect rect; GetWindowRect(window, out rect);
            using (var bitmap = new Bitmap(rect.Right-rect.Left, rect.Bottom-rect.Top)) {
                using (var graphics = Graphics.FromImage(bitmap)) {
                    IntPtr dc = graphics.GetHdc();
                    try { if (!PrintWindow(window, dc, 2)) throw new Exception("PrintWindow failed"); }
                    finally { graphics.ReleaseHdc(dc); }
                }
                bitmap.Save(file, ImageFormat.Png);
            }
        } finally { if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous); }
    }
    public static void CloseWindows(uint process) {
        EnumWindows((window, ignored) => { uint id; GetWindowThreadProcessId(window, out id); if (id == process) PostMessage(window, 0x10, IntPtr.Zero, IntPtr.Zero); return true; }, IntPtr.Zero);
    }
}
'@

$checks = [Collections.Generic.List[string]]::new()
$resourceSamples = [Collections.Generic.List[object]]::new()
$process = $null
$main = [IntPtr]::Zero
$fixtureProcess = [uint32]0
$config = Join-Path $profile 'prototype.ini'
# Match the IPC windows used by EverythingProvider, including the 1.5 alpha instance.
$backendAvailable = [QuickSearchProbe]::FindWindow('EVERYTHING_TASKBAR_NOTIFICATION', $null) -ne [IntPtr]::Zero -or
    [QuickSearchProbe]::FindWindow('EVERYTHING_TASKBAR_NOTIFICATION_(1.5a)', $null) -ne [IntPtr]::Zero
if ($IndexedFixture -and !$backendAvailable) { throw 'Start Everything with the prepared index before using -IndexedFixture.' }

function Assert($condition, [string]$description) {
    if (!$condition) { throw $description }
    $checks.Add($description)
}
function Send($window, [uint32]$message, [long]$wparam = 0, [long]$lparam = 0) {
    [QuickSearchProbe]::SendMessage($window, $message, [IntPtr]$wparam, [IntPtr]$lparam)
}
function Assert-SearchState([scriptblock]$Condition, [string]$Description) {
    Wait-DockTestState $Condition $Description
    $checks.Add($Description)
}
function Click($window, [int]$id) {
    Wait-DockTestState { [QuickSearchProbe]::IsWindowVisible($window) -and
        [QuickSearchProbe]::GetDlgItem($window,$id) -ne [IntPtr]::Zero } "Control $id did not become ready."
    [void](Send ([QuickSearchProbe]::GetDlgItem($window,$id)) 0xf5)
}
function Invoke-ClipboardMenu($list, [int]$row, [int]$command, [int]$items = 5) {
    $point = [QuickSearchProbe]::ItemPoint($list,$row)
    [void][QuickSearchProbe]::PostMessage($list,0x0204,[IntPtr]2,$point)
    [void][QuickSearchProbe]::PostMessage($list,0x0205,[IntPtr]::Zero,$point)
    $menu = Wait-Window '#32768'
    [QuickSearchProbe]::ClickMenuItem($menu,$command,$items)
    Wait-DockTestState { ![QuickSearchProbe]::IsWindow($menu) -or ![QuickSearchProbe]::IsWindowVisible($menu) } 'Clipboard context menu did not close.'
}
function Capture-SearchTheme($window, [string]$name, [bool]$dark) {
    $path = Join-Path $outputFolder $name
    $matches = $false
    foreach ($attempt in 1..5) {
        [void][QuickSearchProbe]::RedrawWindow($window,[IntPtr]::Zero,[IntPtr]::Zero,0x181)
        [QuickSearchProbe]::Capture($window, $path)
        $image = [Drawing.Bitmap]::new($path)
        try {
            $pixel = $image.GetPixel([int]($image.Width * 0.44), [int](8 * [QuickSearchProbe]::GetDpiForWindow($window) / 96.0))
            $matches = if ($dark) { $pixel.R -lt 100 } else { $pixel.R -gt 225 }
        } finally { $image.Dispose() }
        if ($matches) { break }
        Start-Sleep -Milliseconds 30
    }
    Assert $matches "$name search surface uses the expected theme"
}
function Wait-Window([string]$class, [int]$timeout = 5000) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $found = [QuickSearchProbe]::Find($process.Id, $class)
        if ($found -ne [IntPtr]::Zero -and ($class -notin 'WinDock.Settings','#32768' -or [QuickSearchProbe]::IsWindowVisible($found))) { return $found }
        Start-Sleep -Milliseconds 20
    } while ($clock.ElapsedMilliseconds -lt $timeout)
    throw "Window did not open: $class"
}
function Wait-Closed($window) {
    foreach ($attempt in 1..100) { if (![QuickSearchProbe]::IsWindow($window)) { return }; Start-Sleep -Milliseconds 20 }
    throw 'Search window did not close.'
}
function Assert-ClipboardBottomRight($window) {
    Wait-DockTestState { [QuickSearchProbe]::IsWindowVisible($window) } 'Clipboard panel did not finish opening.'
    $bounds = [QuickSearchProbe]::Bounds($window)
    $work = [QuickSearchProbe]::WorkArea($window)
    $margin = 8 * [QuickSearchProbe]::GetDpiForWindow($window) / 96.0
    Assert (($bounds.Bottom - $bounds.Top) -gt ($bounds.Right - $bounds.Left)) 'Corner clipboard panels use a vertical layout.'
    Assert ([Math]::Abs($bounds.Right - ($work.Right - $margin)) -le 2 -and
        [Math]::Abs($bounds.Bottom - ($work.Bottom - $margin)) -le 2) 'The default clipboard shortcut opens at the bottom-right of its work area.'
}
function Open-Search([uint16[]]$keys = @(0x11,0x12,0x20)) {
    [QuickSearchProbe]::Keys($keys)
    $window = Wait-Window 'WinDock.QuickSearch'
    try {
        Wait-DockTestState {
            [QuickSearchProbe]::GetForegroundWindow() -eq $window -and
                ([QuickSearchProbe]::GetProp($window,'WinDock.SearchMatchUs') -ne [IntPtr]::Zero -or
                    [QuickSearchProbe]::GetProp($window,'Nuvio.ClipboardResults') -ne [IntPtr]::Zero)
        } 'Search appeared but did not become ready in the foreground.'
        return $window
    } catch {
        if ([QuickSearchProbe]::IsWindow($window)) { [QuickSearchProbe]::Capture($window,(Join-Path $outputFolder 'focus-failure.png')) }
        Write-Host "Search=$window foreground=$([QuickSearchProbe]::GetForegroundWindow()) last check=$($checks | Select-Object -Last 1)"
        throw
    }
}
function Set-Query($window, [string]$query) {
    [void][QuickSearchProbe]::SendText([QuickSearchProbe]::GetDlgItem($window,101),0x000c,[IntPtr]::Zero,$query)
    if ([QuickSearchProbe]::Text($window) -eq '剪贴板') {
        Wait-DockTestState { [QuickSearchProbe]::GetProp($window,'Nuvio.ClipboardResults') -ne [IntPtr]::Zero } 'Clipboard query did not finish.'
    }
}
function Test-ClipboardImage([Drawing.Bitmap]$expected) {
    $image = [Windows.Forms.Clipboard]::GetImage()
    if (!$image) { return $false }
    try {
        return $image.Width -eq $expected.Width -and $image.Height -eq $expected.Height -and
            $image.GetPixel(0,0).ToArgb() -eq $expected.GetPixel(0,0).ToArgb() -and
            $image.GetPixel($expected.Width - 1,$expected.Height - 1).ToArgb() -eq $expected.GetPixel($expected.Width - 1,$expected.Height - 1).ToArgb()
    } finally { $image.Dispose() }
}
function Assert-FixtureLaunch([string]$Description) {
    Wait-DockTestState { [QuickSearchProbe]::FindWindow('WinDock.TestFixture',$token) -ne [IntPtr]::Zero } $Description
    $fixture = [QuickSearchProbe]::FindWindow('WinDock.TestFixture',$token)
    [void][QuickSearchProbe]::GetWindowThreadProcessId($fixture,[ref]$script:fixtureProcess)
    $launched = [Diagnostics.Process]::GetProcessById($script:fixtureProcess)
    try {
        Assert ($script:fixtureProcess -ne 0) $Description
        [QuickSearchProbe]::CloseWindows($script:fixtureProcess)
        if (!$launched.WaitForExit(5000)) { throw "Search fixture did not exit: $script:fixtureProcess" }
        $script:fixtureProcess = [uint32]0
    } finally { $launched.Dispose() }
}
function Start-Dock {
    $script:process = Start-DockTestProcess $exe $profile
    $script:main = Wait-Window 'WinDock.VisualPrototype'
}
function Stop-Dock {
    if ($process -and !$process.HasExited) {
        [void][QuickSearchProbe]::PostMessage($main,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)
        if (!$process.WaitForExit(5000)) { throw 'Test instance did not exit cleanly.' }
    }
}
function Test-GlobalHotkeys {
    $dockKeys = @(0x11,0x12,0x44)
    $searchKeys = @(0x11,0x12,0x20)
    $clipboardKeys = @(0x11,0x12,0x56)
    foreach ($key in @('AutoHide','QuickSearchEnabled','SearchClipboardEnabled')) {
        [void][QuickSearchProbe]::WritePrivateProfileString('Dock',$key,'1',$config)
    }
    foreach ($key in @('AvoidFullscreen','FollowMouseMonitor')) {
        [void][QuickSearchProbe]::WritePrivateProfileString('Dock',$key,'0',$config)
    }
    Start-Dock
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 32) -ne 0 } 'Dock did not auto-hide.'
    [QuickSearchProbe]::Keys($dockKeys)
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 48) -eq 0 } 'The default Dock shortcut did not reveal the Dock.'
    Assert $true 'Ctrl + Alt + D reveals the Dock with a single press by default'
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'
    foreach ($entry in @(@(205,381,'DockHotkeyDoubleTap'),@(207,383,'SearchHotkeyDoubleTap'),@(208,384,'ClipboardHotkeyDoubleTap'))) {
        Click $panel $entry[0]
        $toggle = [QuickSearchProbe]::GetDlgItem($panel,$entry[1])
        Assert ($toggle -ne [IntPtr]::Zero -and (Send $toggle 0x00f0).ToInt32() -eq 0) "$($entry[2]) defaults to single press"
        Click $panel $entry[1]
        Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock',$entry[2],0,$config) -eq 1) "$($entry[2]) saves immediately"
    }
    Click $panel 207
    Click $panel 334
    [QuickSearchProbe]::Keys($dockKeys)
    Wait-DockTestState { [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,243)) -match '占用' } 'Search did not report a conflict with the Dock shortcut.'
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyKey',0,$config) -eq 32) 'A shortcut conflict preserves the search binding'
    Click $panel 205
    $dockKeys = @(0x11,0x12,0x10,0x79)
    Click $panel 380
    [QuickSearchProbe]::Keys($dockKeys)
    Wait-DockTestState { [QuickSearchProbe]::GetPrivateProfileInt('Dock','DockHotkeyKey',0,$config) -eq 0x79 } 'The custom Dock shortcut was not saved.'
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','DockHotkeyModifiers',0,$config) -eq 7 -and
        [QuickSearchProbe]::GetPrivateProfileInt('Dock','DockHotkeyDoubleTap',0,$config) -eq 1) 'Rebinding the Dock shortcut keeps double press enabled'
    Stop-Dock
    Start-Dock
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 32) -ne 0 } 'Dock did not auto-hide after restart.'
    [QuickSearchProbe]::Keys($dockKeys)
    [QuickSearchProbe]::Keys($searchKeys)
    Start-Sleep -Milliseconds 60
    Assert (((Send $main 0x8031).ToInt32() -band 48) -eq 48 -and
        [QuickSearchProbe]::Find($process.Id,'WinDock.QuickSearch') -eq [IntPtr]::Zero) 'One press leaves Dock and Search closed after restart'
    [QuickSearchProbe]::Keys($dockKeys)
    [QuickSearchProbe]::Keys($searchKeys)
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 48) -eq 0 } 'The second Dock press did not reveal the Dock.'
    $search = Wait-Window 'WinDock.QuickSearch'
    Assert ([QuickSearchProbe]::Text($search) -eq '快捷搜索') 'The saved Dock shortcut and Search count interleaved presses independently'

    [QuickSearchProbe]::Keys($clipboardKeys)
    [QuickSearchProbe]::Keys($searchKeys)
    Start-Sleep -Milliseconds 60
    Assert ([QuickSearchProbe]::IsWindow($search)) 'One press leaves the current panel open after restart'
    [QuickSearchProbe]::Keys($clipboardKeys)
    Wait-DockTestState { ![QuickSearchProbe]::IsWindow($search) } 'The second Clipboard press did not switch panels.'
    $clipboardWindow = Wait-Window 'WinDock.QuickSearch'
    Assert ([QuickSearchProbe]::Text($clipboardWindow) -eq '剪贴板') 'Clipboard counts its own pair across a Search shortcut press'
    Assert-ClipboardBottomRight $clipboardWindow
    [void](Send $clipboardWindow 0x0010)
    Stop-Dock

    foreach ($key in @('DockHotkeyModifiers','DockHotkeyKey','DockHotkeyDoubleTap','SearchHotkeyDoubleTap')) {
        [void][QuickSearchProbe]::WritePrivateProfileString('Dock',$key,$null,$config)
    }
    [void][QuickSearchProbe]::WritePrivateProfileString('Dock','SearchHotkeyModifiers','3',$config)
    [void][QuickSearchProbe]::WritePrivateProfileString('Dock','SearchHotkeyKey','68',$config)
    $dockKeys = @(0x11,0x12,0x44)
    Start-Dock
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 32) -ne 0 } 'Dock did not auto-hide for the legacy shortcut test.'
    [QuickSearchProbe]::Keys($dockKeys)
    $search = Wait-Window 'WinDock.QuickSearch'
    Assert ([QuickSearchProbe]::Text($search) -eq '快捷搜索' -and
        ((Send $main 0x8031).ToInt32() -band 32) -ne 0) 'A saved legacy Search shortcut keeps working when it matches the new Dock default'
    [void](Send $search 0x0010)
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'
    Click $panel 205
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,382)) -match '不可用') 'A conflicting Dock default is reported in Behavior settings'

    Click $panel 207
    Click $panel 330
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 32) -ne 0 } 'Dock did not auto-hide after Search was disabled.'
    [QuickSearchProbe]::Keys($dockKeys)
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 48) -eq 0 } 'Dock did not reclaim its shortcut after Search was disabled.'
    Assert $true 'Disabling Search immediately releases its legacy shortcut to Dock'
    Stop-Dock
    Start-Dock
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'
    Click $panel 207
    Click $panel 330
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','QuickSearchEnabled',0,$config) -eq 1) 'A disabled legacy Search shortcut can be re-enabled after restart'
    [QuickSearchProbe]::Keys($dockKeys)
    $search = Wait-Window 'WinDock.QuickSearch'
    Assert ([QuickSearchProbe]::Text($search) -eq '快捷搜索') 'Re-enabling Search takes back its saved shortcut'
    [void](Send $search 0x0010)
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'
    Click $panel 207
    Click $panel 334
    [QuickSearchProbe]::Keys($searchKeys)
    Wait-DockTestState { [QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyKey',0,$config) -eq 32 } 'The replacement Search shortcut was not saved.'
    Click $panel 205
    Assert (![QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,382))) 'Dock becomes available as soon as Search moves off the shared shortcut'
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 32) -ne 0 } 'Dock did not auto-hide after rebinding Search.'
    [QuickSearchProbe]::Keys($dockKeys)
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 48) -eq 0 } 'The released shortcut did not reveal Dock.'
    Assert $true 'The released shortcut reveals Dock without restarting'

    Stop-Dock
    foreach ($key in @('DockHotkeyModifiers','DockHotkeyKey','DockHotkeyDoubleTap','ClipboardHotkeyDoubleTap')) {
        [void][QuickSearchProbe]::WritePrivateProfileString('Dock',$key,$null,$config)
    }
    [void][QuickSearchProbe]::WritePrivateProfileString('Dock','ClipboardHotkeyModifiers','3',$config)
    [void][QuickSearchProbe]::WritePrivateProfileString('Dock','ClipboardHotkeyKey','68',$config)
    Start-Dock
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 32) -ne 0 } 'Dock did not auto-hide for the legacy Clipboard shortcut test.'
    [QuickSearchProbe]::Keys($dockKeys)
    $clipboardWindow = Wait-Window 'WinDock.QuickSearch'
    Assert ([QuickSearchProbe]::Text($clipboardWindow) -eq '剪贴板') 'A saved legacy Clipboard shortcut keeps working when it matches the new Dock default'
    [void](Send $clipboardWindow 0x0010)
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'
    Click $panel 208
    Click $panel 353
    [QuickSearchProbe]::Keys($dockKeys)
    Wait-DockTestState { ((Send $main 0x8031).ToInt32() -band 48) -eq 0 } 'Dock did not reclaim its shortcut after Clipboard was disabled.'
    Assert $true 'Disabling Clipboard immediately releases its legacy shortcut to Dock'
    Click $panel 353
    [QuickSearchProbe]::Keys($dockKeys)
    $clipboardWindow = Wait-Window 'WinDock.QuickSearch'
    Assert ([QuickSearchProbe]::Text($clipboardWindow) -eq '剪贴板') 'Re-enabling Clipboard takes back its saved shortcut'
    [void](Send $clipboardWindow 0x0010)
}
function Sample-Resources([string]$stage) {
    $process.Refresh()
    $before = $process.TotalProcessorTime.TotalMilliseconds
    $watch = [Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Milliseconds 500
    $process.Refresh()
    $resourceSamples.Add([ordered]@{
        stage = $stage; working_set_bytes = $process.WorkingSet64; private_commit_bytes = $process.PrivateMemorySize64
        handles = $process.HandleCount
        cpu_percent_one_core = ($process.TotalProcessorTime.TotalMilliseconds - $before) * 100 / $watch.Elapsed.TotalMilliseconds
    })
}

try {
    [IO.File]::WriteAllText($config,"[Dock]`r`nSearchAppsOnly=1`r`n",[Text.Encoding]::Unicode)
    $clipboardHistoryFolder = Join-Path $profile 'clipboard-history'
    foreach ($setting in @(@('QuickSearchEnabled','0'), @('SearchHotkeyModifiers','3'), @('SearchHotkeyKey','32'),
        @('Language','1'), @('SearchAppDirectory',$fixtureFolder), @('ClipboardHistoryDirectory',$clipboardHistoryFolder))) {
        [void][QuickSearchProbe]::WritePrivateProfileString('Dock',$setting[0],$setting[1],$config)
    }
    if ($HotkeysOnly) {
        Test-GlobalHotkeys
        $result = [ordered]@{ passed = $true; checks = $checks }
        $result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Report -Encoding UTF8
        $result | ConvertTo-Json -Depth 5
        return
    }
    $token = "QuickSearchFixture$PID"
    $appQuery = 'WinDock Search Fixture search-launch-fixture.exe'
    $fixtureExe = Join-Path $profile 'search-launch-fixture.exe'
    Copy-Item -LiteralPath (Join-Path $root "out\build\$Preset\dock_application_tests.exe") -Destination $fixtureExe
    $shortcutFile = Join-Path $fixtureFolder 'WinDock Search Fixture.lnk'
    $shell = New-Object -ComObject WScript.Shell
    $shortcut = $shell.CreateShortcut($shortcutFile)
    $shortcut.TargetPath = $fixtureExe
    $shortcut.Arguments = "--fixture $token"
    $shortcut.WorkingDirectory = $fixtureFolder
    $shortcut.Save()
    $longName = 'Keyboard Sample with a long application display name'
    $longNameExe = Join-Path $profile 'long-name-sample.exe'
    Copy-Item -LiteralPath $fixtureExe -Destination $longNameExe
    foreach ($variant in @('First','Second')) {
        $directory = Join-Path $fixtureFolder $variant
        [void][IO.Directory]::CreateDirectory($directory)
        $link = Join-Path $directory "$longName.lnk"
        $longNameShortcut = $shell.CreateShortcut($link)
        $longNameShortcut.TargetPath = $longNameExe
        $longNameShortcut.Arguments = "--fixture ${token}$variant"
        $longNameShortcut.Save()
    }

    Start-Dock
    Sample-Resources 'disabled_initial'
    Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,3,32)) 'Disabled feature does not reserve the shortcut'
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'
    Click $panel 207
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,234)) -eq '快捷搜索') 'Chinese settings page is present'
    Assert ([QuickSearchProbe]::GetDlgItem($panel,342) -eq [IntPtr]::Zero) 'Settings has no independent search scope switch'
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,341)) -match 'Everything') 'Search settings explains the file backend'
    $downloadEverything = [QuickSearchProbe]::GetDlgItem($panel,365)
    Assert ([QuickSearchProbe]::IsWindowVisible($downloadEverything) -and [QuickSearchProbe]::IsWindowEnabled($downloadEverything) -and
        [QuickSearchProbe]::Text($downloadEverything) -eq '下载 Everything') 'Everything download is available in Chinese settings while search is disabled'
    Assert ([QuickSearchProbe]::GetDlgItem($panel,353) -eq [IntPtr]::Zero) 'Search settings has no clipboard toggle'
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,344)) -eq '应用列表' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,345)) -eq '应用网格') 'Layout choices apply to apps'
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,348)) -eq '600 DIP') 'Default search width is shown in Settings'
    Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,3,32)) 'Conflict fixture reserves the default shortcut'
    Click $panel 330
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','QuickSearchEnabled',0,$config) -eq 0) 'Shortcut conflict leaves the feature disabled'
    Assert ((Send ([QuickSearchProbe]::GetDlgItem($panel,330)) 0x00f0).ToInt64() -eq 0) 'Failed enable restores the unchecked switch'
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    Click $panel 208
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,234)) -eq '剪贴板' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,358)) -match '删除.*未置顶' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,411)) -eq '保留时长' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,413)) -eq '内容容量上限') 'Clipboard has a localized settings tab and retention notice'
    Assert ((Send ([QuickSearchProbe]::GetDlgItem($panel,353)) 0x00f0).ToInt32() -eq 0 -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,355)) -eq 'Ctrl + Alt + V') 'Clipboard is off by default and has its own shortcut'
    Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,3,0x56)) 'Disabled clipboard does not reserve its shortcut'
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    Click $panel 353
    [void](Send $panel 0x0010)
    $clipboardWindow = Open-Search @(0x11,0x12,0x56)
    Assert ([QuickSearchProbe]::Text($clipboardWindow) -eq '剪贴板' -and
        ![QuickSearchProbe]::IsWindowVisible([QuickSearchProbe]::GetDlgItem($clipboardWindow,105))) 'Default clipboard shortcut works while Quick Search is disabled'
    [QuickSearchProbe]::Keys(0x11,0x12,0x56); Wait-Closed $clipboardWindow
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'; Click $panel 208; Click $panel 353
    Click $panel 207
    Click $panel 330
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','QuickSearchEnabled',0,$config) -eq 1) 'Enabling search persists immediately'
    Assert (![QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,3,32)) 'Enabled feature registers its global shortcut'
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 100
        $statusText = [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,335))
    } while ($statusText -notmatch '\d+' -and $clock.ElapsedMilliseconds -lt 20000)
    Assert ($statusText -match '\d+') 'Application catalog finishes in the background'
    $catalogStatus = $statusText
    [QuickSearchProbe]::Capture($panel,(Join-Path $outputFolder 'settings-zh.png'))

    # Switch language through the actual settings controls.
    Click $panel 201; Click $panel 215; Click $panel 207
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,234)) -eq 'Quick Search') 'English page updates immediately'
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,365)) -eq 'Download Everything') 'Everything download follows the settings language'
    [QuickSearchProbe]::Capture($panel,(Join-Path $outputFolder 'settings-en.png'))
    Click $panel 208
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,234)) -eq 'Clipboard' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,353)) -eq 'Enable clipboard history' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,411)) -eq 'Keep history for' -and
        [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,413)) -eq 'Content size limit') 'Clipboard settings follow the UI language'
    Click $panel 201; Click $panel 216; Click $panel 207
    [void](Send $panel 0x0010)
    Sample-Resources 'enabled_hidden'

    $clock.Restart(); $search = Open-Search; $firstOpenMs = $clock.Elapsed.TotalMilliseconds
    Assert ([QuickSearchProbe]::GetForegroundWindow() -eq $search) 'Global shortcut activates the search window'
    Assert ([Math]::Abs([QuickSearchProbe]::WidthDip($search) - 600) -le 1) 'Default search window is 600 DIP wide'
    Assert ([QuickSearchProbe]::HasFloatingSearchShape($search)) 'The search capsule and category buttons leave transparent gaps'
    $appsUseLightTheme = [Microsoft.Win32.Registry]::GetValue('HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize','AppsUseLightTheme',1)
    Capture-SearchTheme $search 'search-system-zh.png' ($appsUseLightTheme -eq 0)
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    $expectedCategories = @('应用','文件','剪贴板')
    foreach ($category in 0..2) {
        Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,(105 + $category))) -eq $expectedCategories[$category]) 'Search category has the expected accessible label and order'
    }
    [QuickSearchProbe]::Keys(0x10,0x09)
    Wait-DockTestState { [QuickSearchProbe]::FocusedWindow() -eq [QuickSearchProbe]::GetDlgItem($search,107) } 'Clipboard category is not keyboard accessible.'
    [QuickSearchProbe]::Keys(13)
    Wait-DockTestState { [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,103)) -match '启用剪贴板' } 'The disabled clipboard category does not show its settings hint.'
    Assert ((Send $list 0x018b).ToInt32() -eq 0) 'Disabled clipboard category exposes no history'
    Capture-SearchTheme $search 'search-clipboard-off-zh.png' ($appsUseLightTheme -eq 0)
    Click $search 105
    if ($ClipboardFixture) {
        [void](Send $search 0x0010)
        [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
        $panel = Wait-Window 'WinDock.Settings'; Click $panel 207; Click $panel 330; Click $panel 208
        Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,3,0x56)) 'Conflict fixture reserves the clipboard shortcut'
        Click $panel 353
        Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchClipboardEnabled',0,$config) -eq 1) 'Clipboard enable setting saves immediately'
        Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,359)) -match '占用') 'Shortcut conflict is shown without disabling clipboard monitoring'
        [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
        Click $panel 356; [QuickSearchProbe]::Keys(0x11,0x12,0x20)
        Wait-DockTestState { [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,243)) -match '占用' } 'Clipboard accepts the configured search shortcut.'
        Click $panel 356; [QuickSearchProbe]::Keys(0x77)
        Wait-DockTestState { [QuickSearchProbe]::GetPrivateProfileInt('Dock','ClipboardHotkeyKey',0,$config) -eq 0x77 } 'Custom clipboard shortcut was not saved.'
        Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyKey',0,$config) -eq 32) 'Changing the clipboard shortcut preserves the search shortcut'
        [void](Send $panel 0x0010)
        $firstClip = "WinDock $token First`r`n第二行"
        [Windows.Forms.Clipboard]::SetText($firstClip)
        Start-Sleep -Milliseconds 150
        $secondClip = "WinDock $token Second"
        [Windows.Forms.Clipboard]::SetText($secondClip)
        Start-Sleep -Milliseconds 150
        $search = Open-Search @(0x77)
        $list = [QuickSearchProbe]::GetDlgItem($search,102)
        Assert ([QuickSearchProbe]::Text($search) -eq '剪贴板' -and ![QuickSearchProbe]::IsWindowVisible([QuickSearchProbe]::GetDlgItem($search,105))) 'The clipboard shortcut opens a standalone history panel with search disabled'
        Assert ((Send $list 0x018b).ToInt32() -eq 2) 'Clipboard captures while search is closed and displays recent text without a query'
        $point = [QuickSearchProbe]::ItemPoint($list,1)
        [void][QuickSearchProbe]::PostMessage($list,0x0201,[IntPtr]1,$point)
        [void][QuickSearchProbe]::PostMessage($list,0x0202,[IntPtr]::Zero,$point)
        Wait-DockTestState { (Send $list 0x0188).ToInt32() -eq 1 } 'A single click did not select the targeted clipboard entry.'
        Assert ([QuickSearchProbe]::IsWindow($search) -and [Windows.Forms.Clipboard]::GetText() -ceq $secondClip) 'A single click selects the clipboard entry without copying it'
        [void][QuickSearchProbe]::PostMessage($list,0x0203,[IntPtr]1,$point)
        Wait-Closed $search
        Assert ([Windows.Forms.Clipboard]::GetText() -ceq $firstClip) 'Double-click copies the original multiline text'

        $search = Open-Search @(0x77)
        $list = [QuickSearchProbe]::GetDlgItem($search,102)
        Set-Query $search '第二行 first'
        Assert ((Send $list 0x018b).ToInt32() -eq 1) 'Clipboard search matches case-insensitive and CJK terms across lines'
        Set-Query $search ''
        Invoke-ClipboardMenu $list 0 1
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 2 -and [Windows.Forms.Clipboard]::GetText() -ceq $secondClip } 'Right-click Copy did not complete.'
        Assert ([Windows.Forms.Clipboard]::GetText() -ceq $secondClip -and (Send $list 0x018b).ToInt32() -eq 2) 'Right-click Copy targets the clicked entry and keeps it in history'
        $original = [QuickSearchProbe]::ListItemText($list,1)
        Invoke-ClipboardMenu $list 1 4
        Wait-DockTestState { (Send $list 0x0188).ToInt32() -eq 0 -and [QuickSearchProbe]::ListItemText($list,0) -ceq $original } 'Pin did not move the selected entry to the top.'
        Click $search 118
        Wait-DockTestState { [QuickSearchProbe]::GetProp($search,'Nuvio.ClipboardResults') -eq [IntPtr]2 } 'Pinned-only filter did not complete.'
        Assert ([QuickSearchProbe]::ListItemText($list,0) -ceq $original -and
            ![QuickSearchProbe]::IsWindowVisible([QuickSearchProbe]::GetDlgItem($search,115))) 'Pinned-only view shows the matching item and hides the pager'
        Click $search 121
        Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,121)) -eq '已复制' -and
            [Windows.Forms.Clipboard]::GetText() -ceq $firstClip) 'Copy button restores the original text and acknowledges success in the open panel'
        Click $search 110
        Wait-DockTestState { [QuickSearchProbe]::GetProp($search,'Nuvio.ClipboardResults') -eq [IntPtr]3 } 'Reset did not restore both entries.'
        [QuickSearchProbe]::Keys(113)
        $preview = [QuickSearchProbe]::GetDlgItem($search,116)
        Wait-DockTestState { [QuickSearchProbe]::IsWindowVisible($preview) } 'The pinned entry preview did not open.'
        Invoke-ClipboardMenu $list 0 4
        Wait-DockTestState { (Send $list 0x0188).ToInt32() -eq 1 -and [QuickSearchProbe]::ListItemText($list,1) -ceq $original } 'Unpin did not follow the selected entry.'
        Assert ([QuickSearchProbe]::EditText($preview) -ceq $firstClip) 'Unpin keeps the preview and selection together'
        [QuickSearchProbe]::Keys(13); Wait-Closed $search
        Assert ([Windows.Forms.Clipboard]::GetText() -ceq $firstClip) 'Enter copies exactly the previewed entry after unpinning'
        $search = Open-Search @(0x77)
        $list = [QuickSearchProbe]::GetDlgItem($search,102)
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 2 } 'Clipboard did not reopen after Enter.'
        Invoke-ClipboardMenu $list 1 0
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 } 'Right-click Cut did not remove the copied entry.'
        Assert ([Windows.Forms.Clipboard]::GetText() -ceq $firstClip) 'Right-click Cut copies the original text before removing the entry'
        Invoke-ClipboardMenu $list 0 2
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 0 } 'Right-click Delete did not remove the targeted entry.'
        Assert ([Windows.Forms.Clipboard]::GetText() -ceq $firstClip) 'Right-click Delete leaves the system clipboard intact and Cut does not get captured again'

        [Windows.Forms.Clipboard]::SetText($secondClip)
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 } 'The open history did not capture the new text.'
        [QuickSearchProbe]::Keys(13); Wait-Closed $search
        Assert ([Windows.Forms.Clipboard]::GetText() -ceq $secondClip) 'The clipboard entry can also be copied with Enter'
        $fixtureImage = [Drawing.Bitmap]::new(23,17)
        try {
            $fixtureImage.SetPixel(0,0,[Drawing.Color]::Red)
            $fixtureImage.SetPixel(22,16,[Drawing.Color]::Lime)
            [Windows.Forms.Clipboard]::SetImage($fixtureImage)
            $search = Open-Search @(0x77)
            $list = [QuickSearchProbe]::GetDlgItem($search,102)
            Set-Query $search '图片 23×17'
            Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 } 'A copied bitmap was not captured and searchable by size.'
            Assert ([QuickSearchProbe]::ListItemText($list,0) -ceq '图片') 'The image row label omits dimensions'
            [QuickSearchProbe]::Capture($search,(Join-Path $outputFolder 'clipboard-image-zh.png'))
            $point = [QuickSearchProbe]::ItemPoint($list,0)
            [Windows.Forms.Clipboard]::SetText($secondClip)
            Wait-DockTestState { [QuickSearchProbe]::GetProp($search,'Nuvio.ClipboardResults') -eq [IntPtr]2 } 'Image row did not render after replacing the system clipboard.'
            Click $search 119
            Wait-DockTestState { [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,119)) -eq '收起' } 'Image preview did not open.'
            Assert ([Windows.Forms.Clipboard]::GetText() -ceq $secondClip) 'Displaying an image preview preserves the current clipboard text'
            [QuickSearchProbe]::Keys(27)
            Wait-DockTestState { [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,119)) -eq '预览' } 'Escape did not close the image preview.'
            [void][QuickSearchProbe]::PostMessage($list,0x0203,[IntPtr]1,$point)
            Wait-Closed $search
            Assert (Test-ClipboardImage $fixtureImage) 'Double-click restores the image dimensions, orientation and pixel colors'

            [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
            $panel = Wait-Window 'WinDock.Settings'; Click $panel 207; Click $panel 330; [void](Send $panel 0x0010)
            $search = Open-Search
            Click $search 107
            $search = Wait-Window 'WinDock.QuickSearch'
            $list = [QuickSearchProbe]::GetDlgItem($search,102)
            Wait-DockTestState { [QuickSearchProbe]::GetProp($search,'Nuvio.ClipboardResults').ToInt32() -ge 3 } 'The clipboard SVG did not open the saved image and text history.'
            Assert ([QuickSearchProbe]::Text($search) -eq '剪贴板') 'The clipboard SVG opens the same image and text history'
            Set-Query $search '23×17'
            [Windows.Forms.Clipboard]::SetText($secondClip)
            Invoke-ClipboardMenu $list 0 1
            Wait-DockTestState { (Test-ClipboardImage $fixtureImage) } 'Right-click Copy did not restore the image.'
            Assert ((Send $list 0x018b).ToInt32() -eq 1) 'Right-click Copy keeps the image in history'
            [Windows.Forms.Clipboard]::SetText($secondClip)
            Invoke-ClipboardMenu $list 0 0
            Wait-DockTestState { [QuickSearchProbe]::GetProp($search,'Nuvio.ClipboardResults') -eq [IntPtr]1 } 'Right-click Cut did not remove the image.'
            Assert (Test-ClipboardImage $fixtureImage) 'Right-click Cut restores the image before removing it'
            [void](Send $search 0x0010)
        } finally { $fixtureImage.Dispose() }
        [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
        $panel = Wait-Window 'WinDock.Settings'; Click $panel 208; Click $panel 353
        Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchClipboardEnabled',1,$config) -eq 0) 'Clipboard disable setting saves immediately'
        Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,0,0x77)) 'Disabling clipboard releases its custom shortcut'
        [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
        [Windows.Forms.Clipboard]::SetText("WinDock $token Disabled")
        Start-Sleep -Milliseconds 150
        Click $panel 353; [void](Send $panel 0x0010)
        $search = Open-Search
        Click $search 107
        $search = Wait-Window 'WinDock.QuickSearch'
        $list = [QuickSearchProbe]::GetDlgItem($search,102)
        Set-Query $search 'Second'
        Assert ((Send $list 0x018b).ToInt32() -ge 1) 'Disabling and re-enabling preserves earlier history'
        Set-Query $search "$token Disabled"
        Assert ((Send $list 0x018b).ToInt32() -eq 0) 'Disabling stops clipboard monitoring'
        [void](Send $search 0x0010)
        $search = Open-Search
        $list = [QuickSearchProbe]::GetDlgItem($search,102)
    }
    if ($ClipboardOnly) {
        [void](Send $search 0x0010)
        [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
        $panel = Wait-Window 'WinDock.Settings'; Click $panel 208
        $enable = [QuickSearchProbe]::GetDlgItem($panel,353)
        if ((Send $enable 0x00f0).ToInt32() -eq 0) { Click $panel 353 }
        $shortcut = if ($ClipboardFixture) { @(0x77) } else { @(0x11,0x12,0x56) }
        [void](Send $panel 0x0010)
        $search = Open-Search
        Click $search 107
        $clipboardWindow = Wait-Window 'WinDock.QuickSearch'
        Assert ([QuickSearchProbe]::Text($clipboardWindow) -eq '剪贴板' -and
            ![QuickSearchProbe]::IsWindowVisible([QuickSearchProbe]::GetDlgItem($clipboardWindow,105))) 'SVG opens the standalone clipboard panel'
        Assert-ClipboardBottomRight $clipboardWindow
        [QuickSearchProbe]::Keys($shortcut); Wait-Closed $clipboardWindow
        [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
        $panel = Wait-Window 'WinDock.Settings'; Click $panel 208
        Click $panel 356; [QuickSearchProbe]::Keys(0x11,0x12,0x20)
        Wait-DockTestState { [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,243)) -match '占用' } 'Clipboard accepts the active search shortcut.'
        Click $panel 356; [QuickSearchProbe]::Keys(0x76)
        Wait-DockTestState { [QuickSearchProbe]::GetPrivateProfileInt('Dock','ClipboardHotkeyKey',0,$config) -eq 0x76 } 'Changing the clipboard shortcut did not persist.'
        [void](Send $panel 0x0010)
        Stop-Dock
        Start-Dock
        $clipboardWindow = Open-Search @(0x76)
        Assert ([QuickSearchProbe]::Text($clipboardWindow) -eq '剪贴板') 'The custom clipboard shortcut survives restarting Nuvio'
        Assert-ClipboardBottomRight $clipboardWindow
        if ($ClipboardFixture) {
            Set-Query $clipboardWindow "$token Second"
            Assert ([QuickSearchProbe]::GetProp($clipboardWindow,'Nuvio.ClipboardResults').ToInt32() -gt 1) 'Clipboard text survives restarting Nuvio'
        }
        $result = [ordered]@{ passed = $true; checks = $checks; clipboard_capture = [bool]$ClipboardFixture }
        $result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Report -Encoding UTF8
        $result | ConvertTo-Json -Depth 5
        return
    }
    $emptyBounds = New-Object QuickSearchProbe+Rect
    [void][QuickSearchProbe]::GetClientRect($search,[ref]$emptyBounds)
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'Opening search without a keyword shows no applications'
    Set-Query $search '.exe'
    $first = [QuickSearchProbe]::ItemRect($list,0)
    $second = [QuickSearchProbe]::ItemRect($list,1)
    Assert ($first.Left -eq $second.Left -and $second.Top -eq $first.Bottom) 'Missing layout preference defaults to vertical rows'
    [QuickSearchProbe]::Keys(0x28)
    Assert-SearchState { (Send $list 0x0188).ToInt64() -eq 1 } 'Down arrow selects the next result from the input field'
    [QuickSearchProbe]::Keys(0x26)
    Assert-SearchState { (Send $list 0x0188).ToInt64() -eq 0 } 'Up arrow restores the previous selection'
    Set-Query $search $appQuery
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    Assert ((Send $list 0x018b).ToInt64() -eq 1) 'Portable app directory returns the fixture exactly once'
    Start-Sleep -Milliseconds 250
    [QuickSearchProbe]::Capture($search,(Join-Path $outputFolder 'search-zh.png'))
    Sample-Resources 'visible_idle'
    Set-Query $search ''
    $clearedBounds = New-Object QuickSearchProbe+Rect
    [void][QuickSearchProbe]::GetClientRect($search,[ref]$clearedBounds)
    $clearedCount = (Send $list 0x018b).ToInt64()
    Assert ($clearedCount -eq 0 -and $clearedBounds.Bottom -eq $emptyBounds.Bottom) "Clearing input restores the compact window (items=$clearedCount, before=$($emptyBounds.Bottom), after=$($clearedBounds.Bottom))"
    Set-Query $search " `t$([char]0x3000)"
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'Whitespace-only input shows no applications'
    Set-Query $search 'WinDock Search Fixture'
    Set-Query $search 'not-an-app-no-match-73c1'
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'No-match query clears old results'
    Set-Query $search 'WinDock Search Fixture'
    [void](Send ([QuickSearchProbe]::GetDlgItem($search,101)) 0x010d)
    [void][QuickSearchProbe]::PostMessage([QuickSearchProbe]::GetDlgItem($search,101),0x0100,[IntPtr]13,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 80
    Assert ([QuickSearchProbe]::IsWindow($search)) 'Enter during IME composition does not launch'
    [void](Send ([QuickSearchProbe]::GetDlgItem($search,101)) 0x010e)

    $watchShortcutFile = Join-Path $fixtureFolder "Watch Fixture $PID.lnk"
    $watchShortcut = $shell.CreateShortcut($watchShortcutFile)
    $watchShortcut.TargetPath = $fixtureExe
    $watchShortcut.Arguments = "--fixture ${token}Watch"
    $watchShortcut.Save()
    $clock.Restart()
    do {
        Set-Query $search "Watch Fixture $PID"
        if ((Send $list 0x018b).ToInt64() -eq 1) { break }
        Start-Sleep -Milliseconds 100
    } while ($clock.ElapsedMilliseconds -lt 10000)
    Assert ((Send $list 0x018b).ToInt64() -eq 1) 'Directory notification adds new applications without polling'
    Remove-Item -LiteralPath $watchShortcutFile
    $clock.Restart()
    do {
        Set-Query $search "Watch Fixture $PID"
        if ((Send $list 0x018b).ToInt64() -eq 0) { break }
        Start-Sleep -Milliseconds 100
    } while ($clock.ElapsedMilliseconds -lt 10000)
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'Directory notification removes deleted application shortcuts'

    $latencies = [Collections.Generic.List[double]]::new()
    $redrawTimes = [Collections.Generic.List[double]]::new()
    $edit = [QuickSearchProbe]::GetDlgItem($search,101)
    foreach ($iteration in 1..100) {
        $query = @('code','记事','WinDock Search Fixture','no-result-73c1','windows')[$iteration % 5]
        $redrawTimes.Add([QuickSearchProbe]::MeasureInputToPaint($search,$edit,$query))
        $response = [QuickSearchProbe]::GetProp($search,'WinDock.SearchInputPaintUs')
        if ($response -eq [IntPtr]::Zero) { throw 'Search input did not reach a result paint.' }
        $latencies.Add(($response.ToInt64() - 1) / 1000.0)
    }
    $orderedTimes = @($latencies | Sort-Object)
    $orderedRedrawTimes = @($redrawTimes | Sort-Object)
    $latencyP95 = $orderedTimes[94]
    Write-Host ('Forced redraw P95: {0:N2} ms.' -f $orderedRedrawTimes[94])
    Write-Host ('Search input-to-paint P95: {0:N2} ms.' -f $latencyP95)
    Assert ($latencyP95 -lt 50) 'Input-to-results-paint P95 is below 50 ms on the local catalog'
    Assert ($orderedRedrawTimes[94] -lt 50) 'Input-to-forced-paint P95 is below 50 ms on the local catalog'
    Set-Query $search $appQuery
    Assert ([QuickSearchProbe]::GetForegroundWindow() -eq $search -and (Send $list 0x0188).ToInt64() -eq 0) 'The fixture is selected in the foreground before pressing Enter'
    [QuickSearchProbe]::Keys(13)
    Wait-Closed $search
    Assert-FixtureLaunch 'Enter launches the application with original shortcut arguments'

    $search = Open-Search
    Set-Query $search $appQuery
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    [void](Send $list 0x0201 1 0x00140014)
    [void][QuickSearchProbe]::PostMessage($list,0x0202,[IntPtr]::Zero,[IntPtr]0x00140014)
    Wait-Closed $search
    Assert-FixtureLaunch 'Single-clicking a result launches the selected application'

    $search = Open-Search
    [void][QuickSearchProbe]::PostMessage($search,0x0006,[IntPtr]::Zero,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 100
    Assert ([QuickSearchProbe]::IsWindow($search) -and [QuickSearchProbe]::GetForegroundWindow() -eq $search) 'A queued deactivation does not close search after activation has returned'
    [QuickSearchProbe]::Keys(0x11,0x12,0x20); Wait-Closed $search
    $search = Open-Search
    [QuickSearchProbe]::Keys(27); Wait-Closed $search
    Assert $true 'Repeated shortcut toggles and Escape dismisses search'
    Sample-Resources 'closed_after_search'

    # Warm icon jobs and UI resources before sampling repeated open/close cycles.
    $search = Open-Search; Start-Sleep -Milliseconds 300
    [void](Send $search 0x0010); Start-Sleep -Milliseconds 150
    $gdiBefore = [QuickSearchProbe]::GetGuiResources($process.Handle,0)
    $userBefore = [QuickSearchProbe]::GetGuiResources($process.Handle,1)
    $warmOpens = [Collections.Generic.List[double]]::new()
    foreach ($iteration in 1..12) {
        $clock.Restart(); $search = Open-Search; $warmOpens.Add($clock.Elapsed.TotalMilliseconds)
        [void](Send $search 0x0010)
    }
    Start-Sleep -Milliseconds 300
    $gdiAfter = [QuickSearchProbe]::GetGuiResources($process.Handle,0)
    $userAfter = [QuickSearchProbe]::GetGuiResources($process.Handle,1)
    Assert ($gdiAfter -le $gdiBefore + 2) 'Repeated search windows do not grow GDI resources'
    Assert ($userAfter -le $userBefore + 2) 'Repeated search windows do not grow USER resources'

    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'; Click $panel 207
    Click $panel 345
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHorizontal',0,$config) -eq 1) 'Horizontal layout saves immediately'
    $widthSlider = [QuickSearchProbe]::GetDlgItem($panel,347)
    [void](Send $widthSlider 0x0405 1 540)
    [void](Send $panel 0x0114 5 $widthSlider.ToInt64())
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,348)) -eq '540 DIP') 'Dragging the width slider shows the requested width'
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchWidth',600,$config) -eq 600) 'Width preview is saved when the slider is released'
    [void](Send $panel 0x0114 8 $widthSlider.ToInt64())
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchWidth',0,$config) -eq 540) 'Width saves on slider release'
    Click $panel 351
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchTheme',0,$config) -eq 1) 'Light theme saves immediately'
    [QuickSearchProbe]::Capture($panel,(Join-Path $outputFolder 'settings-horizontal-zh.png'))
    [void](Send $panel 0x0010)
    $search = Open-Search
    Assert ([Math]::Abs([QuickSearchProbe]::WidthDip($search) - 540) -le 1) 'Configured width applies to horizontal search'
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'Horizontal layout opens without default cards'
    Set-Query $search 'Keyboard Sample'
    Wait-DockTestState { [QuickSearchProbe]::ListItemText($list,0).StartsWith($longName) } 'The long-name application did not appear.'
    Assert ([QuickSearchProbe]::GetDlgItem($search,104) -eq [IntPtr]::Zero) 'Search results have no separate path display'
    [QuickSearchProbe]::Capture($search,(Join-Path $outputFolder 'search-long-name-zh.png'))
    [QuickSearchProbe]::Keys(0x09)
    Wait-DockTestState { [QuickSearchProbe]::FocusedWindow() -eq [QuickSearchProbe]::GetDlgItem($search,105) } 'Tab did not focus the application category.'
    [QuickSearchProbe]::Keys(0x10,0x09)
    Wait-DockTestState { [QuickSearchProbe]::FocusedWindow() -eq [QuickSearchProbe]::GetDlgItem($search,101) } 'Shift+Tab did not return focus to the search input.'
    Assert $true 'Tab focuses a category button and Shift+Tab returns to input'
    Set-Query $search '.exe'
    $first = [QuickSearchProbe]::ItemRect($list,0)
    $second = [QuickSearchProbe]::ItemRect($list,1)
    Assert ($second.Left -eq $first.Left -and $second.Top -eq $first.Bottom) 'Horizontal grid wraps into another row'
    $client = New-Object QuickSearchProbe+Rect
    [void][QuickSearchProbe]::GetClientRect($list,[ref]$client)
    Assert ($second.Bottom -le $client.Bottom -and $client.Bottom -le ($first.Bottom * 3)) 'The grid shows two or three full rows'
    Assert (![QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,103))) 'Search results omit the keyboard hint'
    [QuickSearchProbe]::Keys(0x28)
    Assert-SearchState { (Send $list 0x0188).ToInt64() -eq 1 } 'Down selects an app in the next grid row'
    [QuickSearchProbe]::Keys(0x26)
    Assert-SearchState { (Send $list 0x0188).ToInt64() -eq 0 } 'Up returns to the first grid row'
    Start-Sleep -Milliseconds 200
    Capture-SearchTheme $search 'search-horizontal-zh.png' $false
    Assert ([QuickSearchProbe]::GetForegroundWindow() -eq $search) 'Search must remain foreground before paging'
    [QuickSearchProbe]::Keys(0x22)
    Wait-DockTestState { (Send $list 0x0188).ToInt32() -gt 1 } 'Search did not select a new page'
    $selected = (Send $list 0x0188).ToInt32()
    $rect = [QuickSearchProbe]::ItemRect($list,$selected)
    Assert ($selected -gt 1 -and (Send $list 0x018e).ToInt64() -gt 0 -and
        $rect.Top -ge 0 -and $rect.Bottom -le $client.Bottom) 'Page Down scrolls the selected grid row into view'
    [void](Send $list 0x0197 0)
    [void][QuickSearchProbe]::PostMessage($list,0x020a,[IntPtr](-7864320),[IntPtr]::Zero)
    Assert-SearchState { (Send $list 0x018e).ToInt64() -gt 0 } 'The mouse wheel scrolls the grid vertically'
    Set-Query $search 'README.md'
    Start-Sleep -Milliseconds 300
    Assert ((Send $list 0x018b).ToInt64() -eq 0 -and [QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($search,103)) -eq '没有匹配的应用。') 'The horizontal grid ignores indexed files and file search status'
    Set-Query $search $appQuery
    Assert ((Send $list 0x018b).ToInt64() -eq 1) 'Card launch query returns the fixture alone'
    [void][QuickSearchProbe]::GetClientRect($list,[ref]$client)
    [void][QuickSearchProbe]::PostMessage($list,0x0202,[IntPtr]::Zero,[IntPtr](0x00140000 + $client.Right - 20))
    Start-Sleep -Milliseconds 50
    Assert ([QuickSearchProbe]::IsWindow($search)) 'Clicking an empty grid cell does not open an app'
    [void][QuickSearchProbe]::PostMessage($list,0x0202,[IntPtr]::Zero,[IntPtr]0x00140014)
    Wait-Closed $search
    Assert-FixtureLaunch 'Clicking a card launches the selected application'
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'; Click $panel 207
    Click $panel 352
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchTheme',0,$config) -eq 2) 'Dark theme saves immediately'
    [void][QuickSearchProbe]::SetForegroundWindow($panel)
    Wait-DockTestState { [QuickSearchProbe]::GetForegroundWindow() -eq $panel } 'Settings did not gain focus before shortcut recording.'
    Click $panel 334
    [QuickSearchProbe]::Keys(0x73) # F4
    Wait-DockTestState { [QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyKey',0,$config) -eq 0x73 } 'The recorded F4 shortcut was not saved.'
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyKey',0,$config) -eq 0x73) 'Custom F4 shortcut is recorded and saved'
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyModifiers',9,$config) -eq 0) 'Single function key is saved without modifiers'
    Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,0,0x74)) 'Conflict fixture reserves F5'
    Click $panel 334
    [void][QuickSearchProbe]::PostMessage([QuickSearchProbe]::GetDlgItem($panel,334),0x0100,[IntPtr]0x74,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 100
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHotkeyKey',0,$config) -eq 0x73) 'Conflicting replacement retains the previous F4 shortcut'
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    Click $panel 337
    $search = Wait-Window 'WinDock.QuickSearch'
    Start-Sleep -Milliseconds 100
    [void][QuickSearchProbe]::SetForegroundWindow($panel)
    Wait-Closed $search
    Assert $true 'Search closes when focus moves to another window'
    [void](Send $panel 0x0010)
    [QuickSearchProbe]::Keys(0x73); $search = Wait-Window 'WinDock.QuickSearch'
    Assert $true 'Custom F4 shortcut opens search'
    [void](Send $search 0x0010)
    Stop-Dock
    Start-Dock
    $search = Open-Search @(0x73)
    Assert $true 'Enabled state and shortcut survive a process restart'
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    Set-Query $search '.exe'
    $bounds = [QuickSearchProbe]::ItemRect($list,0)
    $rowDip = ($bounds.Bottom - $bounds.Top) * 96.0 / [QuickSearchProbe]::GetDpiForWindow($search)
    Assert ([Math]::Abs($rowDip - 90) -le 1) 'Horizontal layout survives a process restart'
    Assert ([Math]::Abs([QuickSearchProbe]::WidthDip($search) - 540) -le 1) 'Configured width survives a process restart'
    Start-Sleep -Milliseconds 250
    Capture-SearchTheme $search 'search-horizontal-dark-zh.png' $true
    Click $search 105
    # Wait for the asynchronous file results to settle before measuring or moving the thumb.
    $footer = [QuickSearchProbe]::GetDlgItem($search,103)
    Wait-DockTestState {
        $status = [QuickSearchProbe]::Text($footer)
        if ($backendAvailable) { return !$status }
        return $status -match '不可用'
    } 'Mixed search did not finish before scrollbar interaction.' 10000
    $scrollbar = [QuickSearchProbe]::GetDlgItem($search,117)
    Assert ([QuickSearchProbe]::IsWindowVisible($scrollbar)) 'Overflowing mixed results show the themed scrollbar'
    Capture-SearchTheme $search 'search-scrollbar-dark-zh.png' $true
    $track = [QuickSearchProbe]::ChildBounds($search,$scrollbar)
    $trackHeight = $track.Bottom - $track.Top
    $trackWidth = $track.Right - $track.Left
    $scale = [QuickSearchProbe]::GetDpiForWindow($search) / 96.0
    $thumbY = [int](10 * $scale)
    $preview = [Drawing.Bitmap]::new((Join-Path $outputFolder 'search-scrollbar-dark-zh.png'))
    try {
        $thumb = $preview.GetPixel($track.Left + [int]($trackWidth / 2),$track.Top + $thumbY)
        $gutter = $preview.GetPixel($track.Left,$track.Top + $thumbY)
        Assert ($thumb.R -gt ($gutter.R + 40) -and $thumb.R -lt 210 -and $gutter.R -lt 90) 'The dark scrollbar paints a gray thumb over a matching dark gutter'
    } finally { $preview.Dispose() }
    $middle = [int]($trackWidth / 2)
    $thumbPoint = $middle + $thumbY * 65536
    $bottomPoint = $middle + ($trackHeight - 1) * 65536
    [void](Send $scrollbar 0x0201 1 $bottomPoint)
    [void](Send $scrollbar 0x0202 0 $bottomPoint)
    Assert ((Send $list 0x018e).ToInt32() -gt 0) 'Clicking the scrollbar track moves down a page'
    [void](Send $list 0x0197 0)
    [void](Send $scrollbar 0x0201 1 $thumbPoint)
    [void](Send $scrollbar 0x0200 1 $bottomPoint)
    [void](Send $scrollbar 0x0202 0 $bottomPoint)
    $item = [QuickSearchProbe]::ItemRect($list,0)
    $lastTop = (Send $list 0x018b).ToInt32() - [int][Math]::Floor($trackHeight / ($item.Bottom - $item.Top))
    Assert ((Send $list 0x018e).ToInt32() -eq $lastTop) 'Dragging the scrollbar thumb reaches the last full page'
    [void](Send $list 0x0197 0)
    [void][QuickSearchProbe]::PostMessage($scrollbar,0x020a,[IntPtr](-7864320),[IntPtr]::Zero)
    Assert-SearchState { (Send $list 0x018e).ToInt32() -gt 0 } 'The mouse wheel scrolls the list over the scrollbar'
    Set-Query $search $appQuery
    Assert (![QuickSearchProbe]::IsWindowVisible($scrollbar)) 'A short result list hides the themed scrollbar'
    [void](Send $search 0x0010)
    Stop-Dock
    Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,0,0x73)) 'Startup conflict fixture reserves F4'
    Start-Dock
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'; Click $panel 207
    Assert ([QuickSearchProbe]::Text([QuickSearchProbe]::GetDlgItem($panel,335)) -match '快捷键') 'Startup conflict is reported while Dock and Settings remain usable'
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    Click $panel 330
    Assert ([QuickSearchProbe]::RegisterHotKey([IntPtr]::Zero,0x5740,0,0x73)) 'Disabling search releases custom hotkey immediately'
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    Click $panel 330
    Click $panel 344
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchHorizontal',1,$config) -eq 0) 'Vertical layout saves immediately'
    Click $panel 337
    $search = Wait-Window 'WinDock.QuickSearch'
    Assert ([Math]::Abs([QuickSearchProbe]::WidthDip($search) - 540) -le 1) 'Configured width also applies to vertical search'
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    $footer = [QuickSearchProbe]::GetDlgItem($search,103)
    $fileTimes = @()
    Set-Query $search 'WinDock Search Fixture'
    Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 -and
        [QuickSearchProbe]::ListItemText($list,0) -match 'WinDock Search Fixture' -and
        ![QuickSearchProbe]::Text($footer) } 'Search did not open with the app filter selected.'
    Click $search 105
    if ($IndexedFixture) {
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 2 } 'Clicking the default app filter did not restore both sources.' 2500
        $mixedApp = [QuickSearchProbe]::ListItemText($list,0)
        $mixedFile = [QuickSearchProbe]::ListItemText($list,1)
        Assert ($mixedFile -match '^WinDock Search Fixture\..+$') 'The matching file is visible beside the app'
        Assert ((Send $list 0x0188).ToInt32() -in @(0,1)) 'A result remains selected as both sources finish'
        [QuickSearchProbe]::Capture($search,(Join-Path $outputFolder 'search-mixed-zh.png'))
    } elseif ($backendAvailable) {
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 -and ![QuickSearchProbe]::Text($footer) } `
            'Connected file search did not retain the matching app after completing an empty file query.'
    } else {
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 -and
            [QuickSearchProbe]::Text($footer) -match '不可用' } 'Clearing the app filter did not retain the app and show the unavailable file status.'
    }
    Click $search 105
    Assert ((Send $list 0x018b).ToInt32() -eq 1 -and ![QuickSearchProbe]::Text($footer)) 'App filter hides files and their status without clearing the query'
    if ($IndexedFixture) {
        Assert ($mixedApp -ne $mixedFile -and [QuickSearchProbe]::ListItemText($list,0) -eq $mixedApp) 'The app filter retains the same application as the mixed list'
    }
    Click $search 106
    if ($IndexedFixture) {
        Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 -and
            [QuickSearchProbe]::ListItemText($list,0) -eq $mixedFile } 'File filter did not retain the query and show only files.' 2500
        Click $search 106
        Assert ((Send $list 0x018b).ToInt32() -eq 2) 'Clicking the active file filter restores both sources'
        Click $search 106
    }
    Set-Query $search ''
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'File search opens without default results'
    Set-Query $search 'WinDock Search Fixture'
    if ($IndexedFixture) {
        $clock.Restart()
        while ((Send $list 0x018b).ToInt64() -lt 1 -and $clock.ElapsedMilliseconds -lt 2500) { Start-Sleep -Milliseconds 2 }
        Assert ((Send $list 0x018b).ToInt64() -eq 1) "File query returns only the indexed file (status: $([QuickSearchProbe]::Text($footer)))"
        Capture-SearchTheme $search 'search-files-zh.png' $true
        foreach ($iteration in 1..40) {
            Set-Query $search 'README.md'
            $clock.Restart(); Set-Query $search 'WinDock Search Fixture'
            Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 -and
                [QuickSearchProbe]::ListItemText($list,0) -match 'WinDock Search Fixture' } 'Latest file query did not return its file' 2000
            $fileTimes += $clock.Elapsed.TotalMilliseconds
        }
        Assert $true 'Rapid edits show the latest file query'
        Set-Query $search 'README.md'
        $clock.Restart()
        while ((Send $list 0x018b).ToInt64() -eq 0 -and $clock.ElapsedMilliseconds -lt 2000) { Start-Sleep -Milliseconds 2 }
        Assert ((Send $list 0x018b).ToInt64() -eq 1 -and (Send $list 0x0188).ToInt64() -eq 0) 'A file-only match is selected'
    } elseif ($backendAvailable) {
        Wait-DockTestState { (Send $list 0x018b).ToInt64() -eq 0 -and
            [QuickSearchProbe]::Text($footer) -match '没有匹配的文件' } 'Connected file search did not complete an empty fixture query.' 10000
        Assert $true 'The file category shows no app results when the connected index has no fixture match'
    } else {
        $clock.Restart()
        while ([QuickSearchProbe]::Text($footer) -notmatch '不可用' -and $clock.ElapsedMilliseconds -lt 10000) { Start-Sleep -Milliseconds 20 }
        Assert ([QuickSearchProbe]::Text($footer) -match '不可用.*快捷搜索设置中下载') 'Missing Everything points to the download in search settings'
        Assert ((Send $list 0x018b).ToInt64() -eq 0) 'The file category does not show apps when Everything is unavailable'
    }
    Set-Query $search 'WinDock Search Fixture'
    Click $search 105
    Wait-DockTestState { (Send $list 0x018b).ToInt32() -eq 1 } 'Changing categories did not retain the query and return the fixture application.'
    Start-Sleep -Milliseconds 350
    Assert ((Send $list 0x018b).ToInt32() -eq 1 -and ![QuickSearchProbe]::Text($footer)) 'Stale file search does not change the app list or its status'
    [void](Send $search 0x0010)
    Stop-Dock
    Start-Dock
    $search = Open-Search @(0x73)
    $list = [QuickSearchProbe]::GetDlgItem($search,102)
    Set-Query $search '.exe'
    $bounds = [QuickSearchProbe]::ItemRect($list,0)
    $rowDip = ($bounds.Bottom - $bounds.Top) * 96.0 / [QuickSearchProbe]::GetDpiForWindow($search)
    Assert ([Math]::Abs($rowDip - 42) -le 1) 'Vertical layout survives a restart'
    [void](Send $search 0x0010)
    [void][QuickSearchProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    $panel = Wait-Window 'WinDock.Settings'; Click $panel 207
    Click $panel 350
    Assert ([QuickSearchProbe]::GetPrivateProfileInt('Dock','SearchTheme',-1,$config) -eq 0) 'Follow system can be restored'
    [void](Send $panel 0x0010)
    $process.Refresh()
    $fileLatency = if ($fileTimes.Count) {
        $times = @($fileTimes | Sort-Object)
        @{p50=$times[19]; p95=$times[37]; max=$times[-1]}
    }
    $result = [ordered]@{
        passed = $true; checks = $checks; catalog = $catalogStatus
        input_to_forced_paint_ms = @{ p50 = $orderedRedrawTimes[49]; p95 = $orderedRedrawTimes[94]; max = $orderedRedrawTimes[-1] }
        input_to_results_paint_ms = @{ p50 = $orderedTimes[49]; p95 = $latencyP95; max = $orderedTimes[-1] }
        initial_window_open_ms = $firstOpenMs
        warm_window_open_ms = @($warmOpens | Sort-Object)
        gdi_before_after = @($gdiBefore,$gdiAfter); user_before_after = @($userBefore,$userAfter)
        working_set_bytes = $process.WorkingSet64; private_commit_bytes = $process.PrivateMemorySize64
        file_search = if ($IndexedFixture) { 'Everything IPC with isolated fixture index' } elseif ($backendAvailable) { 'Everything online without indexed fixture' } else { 'Unavailable backend verified' }
        file_input_to_list_ms = $fileLatency
        clipboard_capture = [bool]$ClipboardFixture
        resource_samples = $resourceSamples
    }
    $result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Report -Encoding UTF8
    $result | ConvertTo-Json -Depth 5
} finally {
    if ($fixtureProcess) { [QuickSearchProbe]::CloseWindows($fixtureProcess) }
    [void][QuickSearchProbe]::UnregisterHotKey([IntPtr]::Zero,0x5740)
    try { Stop-Dock } finally {
        if ($ClipboardFixture -and $firstClip) { [Windows.Forms.Clipboard]::Clear() }
    }
}
