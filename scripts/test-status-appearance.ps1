param([string]$Report = '', [ValidateSet('release','debug','portable')][string]$Preset = 'release', [int]$DisplayIndex = 0)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\status-appearance\appearance.json' }
$profile = New-DockTestProfile $exe $Report
$config = Join-Path $profile 'prototype.ini'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @'
using System;
using System.Text;
using System.Drawing;
using System.Runtime.InteropServices;
public static class StatusAppearanceProbe {
    public delegate bool Enumerator(IntPtr window, IntPtr extra);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator callback, IntPtr extra);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int count);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out Rect bounds);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromPoint(Point point, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
    [DllImport("dwmapi.dll")] public static extern int DwmFlush();
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section, string key, int fallback, string path);
    public static IntPtr Find(int process, string className) {
        return FindOnMonitor(process, className, IntPtr.Zero);
    }
    public static IntPtr FindOnMonitor(int process, string className, IntPtr monitor) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((window, extra) => {
            uint owner; GetWindowThreadProcessId(window, out owner);
            var name = new StringBuilder(128); GetClassName(window, name, name.Capacity);
            if (owner == process && name.ToString() == className &&
                (monitor == IntPtr.Zero || MonitorFromWindow(window, 2) == monitor)) { found = window; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static int RightmostInk(Bitmap image, int left, int right, int top, int bottom, Color background) {
        for (int x = right - 1; x >= left; --x) for (int y = top; y < bottom; ++y) {
            var color = image.GetPixel(x, y);
            if (Math.Abs(color.R - background.R) + Math.Abs(color.G - background.G) + Math.Abs(color.B - background.B) > 90) return x;
        }
        return -1;
    }
    public static int CountInk(Bitmap image, int left, int right, Color background, int direction) {
        int count = 0;
        for (int x = left; x < right; ++x) for (int y = 4; y < image.Height - 4; ++y) {
            var color = image.GetPixel(x, y);
            int delta = color.R + color.G + color.B - background.R - background.G - background.B;
            if (delta * direction > 48) ++count;
        }
        return count;
    }
}
'@
function Assert($ok, [string]$message) { if (!$ok) { throw $message }; $script:checks++ }
function Send([IntPtr]$window, [uint32]$message, [long]$wparam = 0, [long]$lparam = 0) {
    [StatusAppearanceProbe]::SendMessage($window, $message, [IntPtr]$wparam, [IntPtr]$lparam)
}
function Control([int]$id) {
    $child = [StatusAppearanceProbe]::GetDlgItem($panel, $id)
    if ($child -eq [IntPtr]::Zero) { $child = [StatusAppearanceProbe]::GetDlgItem([StatusAppearanceProbe]::GetDlgItem($panel, 367), $id) }
    $child
}
function Click([int]$id) { [void](Send (Control $id) 0xf5) }
function Start-Dock {
    $script:process = Start-DockTestProcess $exe $profile
    Wait-DockTestState {
        $script:main = [StatusAppearanceProbe]::Find($process.Id, 'WinDock.VisualPrototype')
        $script:status = [StatusAppearanceProbe]::FindOnMonitor($process.Id, 'WinDock.StatusBar', $targetMonitor)
        $main -ne [IntPtr]::Zero -and $status -ne [IntPtr]::Zero
    } 'Nuvio did not start.'
    Wait-DockTestState { [StatusAppearanceProbe]::IsWindowVisible($main) } 'Nuvio did not finish positioning its windows.'
    $script:status = [StatusAppearanceProbe]::FindOnMonitor($process.Id, 'WinDock.StatusBar', $targetMonitor)
    Assert ($status -ne [IntPtr]::Zero) 'The requested display has no status bar after startup.'
    [void](Send $main 0x111 12)
    $script:panel = [StatusAppearanceProbe]::Find($process.Id, 'WinDock.Settings')
    Assert ($panel -ne [IntPtr]::Zero) 'Settings did not open.'
    Assert ((Control 202) -ne [IntPtr]::Zero) 'The status bar navigation item is missing.'
    Click 202
    Assert ((Control 403) -ne [IntPtr]::Zero) 'The Nuvio icon switch is missing.'
    $script:bounds = [StatusAppearanceProbe+Rect]::new()
    Assert ([StatusAppearanceProbe]::GetWindowRect($status, [ref]$script:bounds)) 'Status bar bounds unavailable.'
    $script:scale = [StatusAppearanceProbe]::GetDpiForWindow($status) / 96.0
}
function Stop-Dock {
    [void][StatusAppearanceProbe]::PostMessage($main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Assert ($process.WaitForExit(5000) -and $process.ExitCode -eq 0) 'Nuvio did not close normally.'
}
function Capture-Bar([string]$name = '') {
    $backdrop.Bounds = [Drawing.Rectangle]::new($bounds.Left, $bounds.Top, $bounds.Right - $bounds.Left, $bounds.Bottom - $bounds.Top)
    $backdrop.Refresh()
    [void][StatusAppearanceProbe]::SetWindowPos($status, [IntPtr](-1), 0, 0, 0, 0, 0x13)
    [void](Send $status 0xf)
    [void][StatusAppearanceProbe]::DwmFlush()
    Start-Sleep -Milliseconds 100
    $image = [Drawing.Bitmap]::new($bounds.Right - $bounds.Left, $bounds.Bottom - $bounds.Top)
    $graphics = [Drawing.Graphics]::FromImage($image)
    try { $graphics.CopyFromScreen($bounds.Left, $bounds.Top, 0, 0, $image.Size) }
    finally { $graphics.Dispose() }
    if ($name) { $image.Save((Join-Path (Split-Path -Parent $Report) $name), [Drawing.Imaging.ImageFormat]::Png) }
    $image
}
function Set-Opacity([int]$opacity) {
    [void](Send (Control 396) 0x405 1 $opacity)
    [void](Send $panel 0x114 4 (Control 396).ToInt64())
    [void](Send $panel 0x114 8 (Control 396).ToInt64())
}
function Set-Color([int]$preset) {
    [void](Send (Control 393) 0x14e $preset)
    [void](Send $panel 0x111 (393 -bor (1 -shl 16)) (Control 393).ToInt64())
}
function Assert-Color([Drawing.Color]$actual, [Drawing.Color]$expected, [string]$message) {
    Assert ([Math]::Abs([int]$actual.R - $expected.R) -le 2 -and
        [Math]::Abs([int]$actual.G - $expected.G) -le 2 -and
        [Math]::Abs([int]$actual.B - $expected.B) -le 2) "$message Actual $actual, expected $expected."
}
function Own-Hit {
    $x = $bounds.Right - [int](28 * $scale); $y = [int](($bounds.Top + $bounds.Bottom) / 2)
    (Send $status 0x84 0 (($x -band 0xffff) -bor (($y -band 0xffff) -shl 16))).ToInt32()
}
function Assert-TransparentClock($image, [Drawing.Color]$background, [int]$direction, [int]$rightInset) {
    $left = $image.Width - [int](($rightInset + 86) * $scale)
    $right = $image.Width - [int]($rightInset * $scale)
    Assert ([StatusAppearanceProbe]::CountInk($image, $left, $right, $background, $direction) -gt 30) 'The clock did not choose ink that contrasts with the backdrop.'
    Assert ([StatusAppearanceProbe]::CountInk($image, $left, $right, $background, -$direction) -eq 0) 'The clock still has a contrasting outline.'
}
$process = $null; $backdrop = $null; $checks = 0
$previousDpi = [StatusAppearanceProbe]::SetThreadDpiAwarenessContext([IntPtr](-4))
$screen = [Windows.Forms.Screen]::AllScreens[$DisplayIndex]
if ($null -eq $screen) { throw "Display index $DisplayIndex is unavailable." }
$point = [StatusAppearanceProbe+Point]::new()
$point.X = $screen.Bounds.Left + 1; $point.Y = $screen.Bounds.Top + 1
$targetMonitor = [StatusAppearanceProbe]::MonitorFromPoint($point, 0)
Assert ($targetMonitor -ne [IntPtr]::Zero) 'The requested display could not be resolved.'
try {
    [IO.File]::WriteAllText($config, "[Dock]`r`nLanguage=1`r`nFollowMouseMonitor=0`r`nHideWindowsTaskbar=0`r`nStatusBarTrayIcons=0`r`nStatusBarMaterial=2`r`nStatusBarOpacity=0`r`nStatusBarBackgroundColor=10776126`r`n", [Text.Encoding]::Unicode)
    Start-Dock
    Assert ((Send (Control 393) 0x146).ToInt32() -eq 5) 'The status bar should expose only the five built-in color themes.'
    Assert ((Send (Control 393) 0x147).ToInt32() -eq 3) 'A saved custom color should map to its nearest built-in theme.'
    Assert ((Control 394) -eq [IntPtr]::Zero) 'The status bar should not expose a custom color picker.'
    Assert ((Send (Control 403) 0xf0).ToInt32() -eq 1) 'Existing profiles should show the Nuvio icon by default.'
    Assert ((Own-Hit) -eq 1) 'The visible Nuvio icon has no hit target.'
    Assert ((Send (Control 396) 0x401).ToInt32() -eq 0) 'The opacity slider cannot reach zero.'
    $backdrop = [Windows.Forms.Form]::new()
    $backdrop.FormBorderStyle = 'None'; $backdrop.ShowInTaskbar = $false; $backdrop.TopMost = $true
    $backdrop.StartPosition = 'Manual'; $backdrop.AutoScaleMode = 'None'
    $backdrop.Bounds = [Drawing.Rectangle]::new($bounds.Left, $bounds.Top, $bounds.Right - $bounds.Left, $bounds.Bottom - $bounds.Top)
    $firstBackground = [Drawing.Color]::FromArgb(48, 70, 98)
    $secondBackground = [Drawing.Color]::FromArgb(190, 204, 216)
    $backdrop.BackColor = $firstBackground; $backdrop.Show(); [Windows.Forms.Application]::DoEvents()
    Start-Sleep -Milliseconds 1100
    $image = Capture-Bar 'transparent-icon-shown.png'
    try {
        $corner = [StatusAppearanceProbe+Point]::new()
        $corner.X = $bounds.Right - [int](46 * $scale); $corner.Y = $bounds.Top + 1
        Assert ([StatusAppearanceProbe]::WindowFromPoint($corner) -eq $status) 'The transparent Nuvio button loses its hit area around the icon.'
        foreach ($y in @(1, [int](5 * $scale), ($image.Height - 1))) {
            Assert-Color ($image.GetPixel(40, $y)) $firstBackground 'Zero opacity still paints a background or border.'
        }
        Assert-Color ($image.GetPixel($image.Width - [int](142 * $scale), [int](5 * $scale))) $firstBackground 'The clock still has a background block.'
        $clockRightBefore = [StatusAppearanceProbe]::RightmostInk($image, $image.Width - [int](146 * $scale),
            $image.Width - [int](60 * $scale), 1, $image.Height - 1, $firstBackground)
        Assert ($clockRightBefore -ge 0) 'The transparent clock is missing.'
        Assert-TransparentClock $image $firstBackground 1 60
        Assert ([StatusAppearanceProbe]::RightmostInk($image, $image.Width - [int](39 * $scale),
            $image.Width - [int](17 * $scale), 1, $image.Height - 1, $firstBackground) -ge 0) 'The Nuvio icon is missing.'
    } finally { $image.Dispose() }
    Click 403
    Assert ((Own-Hit) -eq -1) 'The hidden Nuvio icon still has a hit target.'
    Assert ([StatusAppearanceProbe]::GetPrivateProfileInt('Dock', 'ShowStatusBarIcon', -1, $config) -eq 0) 'The Nuvio icon preference was not saved.'
    $image = Capture-Bar 'transparent-icon-hidden.png'
    try {
        $clockRightAfter = [StatusAppearanceProbe]::RightmostInk($image, $image.Width - [int](102 * $scale),
            $image.Width - [int](16 * $scale), 1, $image.Height - 1, $firstBackground)
        Assert ([Math]::Abs($clockRightAfter - $clockRightBefore - 44 * $scale) -le 3 * $scale) 'The clock did not move right after hiding the icon.'
    } finally { $image.Dispose() }
    $backdrop.BackColor = $secondBackground
    $backdrop.Refresh()
    Start-Sleep -Milliseconds 1100
    $image = Capture-Bar 'transparent-light-backdrop.png'
    try {
        Assert-Color ($image.GetPixel(40, 5)) $secondBackground 'Transparent glass does not reveal changes behind the bar.'
        Assert-TransparentClock $image $secondBackground -1 16
    }
    finally { $image.Dispose() }
    Click 389; Set-Color 2
    $image = Capture-Bar 'solid-midnight.png'
    try { Assert-Color ($image.GetPixel(40, 5)) ([Drawing.Color]::FromArgb(43, 49, 60)) 'Solid mode shifts the selected theme color.' }
    finally { $image.Dispose() }
    Click 391; Set-Opacity 100
    $image = Capture-Bar
    try { $overSecond = $image.GetPixel(40, 5) } finally { $image.Dispose() }
    $backdrop.BackColor = $firstBackground
    $image = Capture-Bar
    try { $overFirst = $image.GetPixel(40, 5) } finally { $image.Dispose() }
    foreach ($channel in @('R', 'G', 'B')) {
        $expectedDelta = 0.3 * ($secondBackground.$channel - $firstBackground.$channel)
        Assert ([Math]::Abs($overSecond.$channel - $overFirst.$channel - $expectedDelta) -le 3) 'Clear glass does not use the Dock alpha blend.'
    }
    Click 390; Set-Opacity 64; Set-Color 3
    $image = Capture-Bar 'frosted-ocean.png'; $image.Dispose()
    Set-Opacity 0
    foreach ($message in @(0x31a, 0x31e, 0x2e0)) { [void](Send $status $message) }
    $image = Capture-Bar
    try { Assert-Color ($image.GetPixel(40, 5)) $firstBackground 'Theme or DPI changes reset transparency.' }
    finally { $image.Dispose() }
    Click 387
    Assert (![StatusAppearanceProbe]::IsWindowEnabled((Control 403))) 'The icon toggle stays enabled with the status bar off.'
    Click 387
    $script:status = [StatusAppearanceProbe]::FindOnMonitor($process.Id, 'WinDock.StatusBar', $targetMonitor)
    Assert ((Own-Hit) -eq -1) 'Recreating the status bar reset icon visibility.'
    Stop-Dock; Start-Dock
    Assert ((Send (Control 403) 0xf0).ToInt32() -eq 0) 'Hidden Nuvio icon returned after restart.'
    Assert ((Send (Control 396) 0x400).ToInt32() -eq 0) 'Zero opacity did not survive restart.'
    $image = Capture-Bar 'restarted-transparent.png'
    try { Assert-Color ($image.GetPixel(40, 5)) $firstBackground 'The restarted bar lost background transparency.' }
    finally { $image.Dispose() }
    Stop-Dock
    $result = [pscustomobject]@{ passed = $true; checks = $checks; display = $screen.DeviceName; dpi = [int]($scale * 96); bounds = $bounds; profile = $profile }
    $result | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Report -Encoding utf8
    $result
} finally {
    if ($process -and !$process.HasExited) { Stop-Dock }
    if ($backdrop) { $backdrop.Close(); $backdrop.Dispose() }
    if ($previousDpi -ne [IntPtr]::Zero) { [void][StatusAppearanceProbe]::SetThreadDpiAwarenessContext($previousDpi) }
}
