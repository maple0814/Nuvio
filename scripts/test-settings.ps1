param(
    [string]$Report = '',
    [ValidateSet('release','debug')][string]$Preset = 'release',
    [switch]$LeaveOpen
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\settings-panel.json' }
if (!(Test-Path -LiteralPath $exe)) { throw 'Build the Release executable first.' }

if (!('WinDockSettingsProbe' -as [type])) {
    Add-Type @'
using System;
using System.IO;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class WinDockSettingsProbe {
    public delegate bool Enumerator(IntPtr h, IntPtr extra);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct Size { public int Width, Height; }
    [StructLayout(LayoutKind.Sequential)] public struct AppBarData {
        public uint Size; public IntPtr Window; public uint Callback, Edge; public Rect Bounds; public IntPtr Parameter;
    }
    [StructLayout(LayoutKind.Sequential)] struct BitmapInfo {
        public uint Size; public int Width, Height; public ushort Planes, BitCount;
        public uint Compression, SizeImage; public int XPels, YPels; public uint Used, Important;
    }
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator callback, IntPtr extra);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder name, int n);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder text, int n);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", EntryPoint="GetDlgItem")] static extern IntPtr NativeGetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] public static extern IntPtr GetNextDlgTabItem(IntPtr panel, IntPtr control, bool previous);
    public static IntPtr GetDlgItem(IntPtr h, int id) {
        IntPtr control = NativeGetDlgItem(h, id);
        return control != IntPtr.Zero ? control : NativeGetDlgItem(NativeGetDlgItem(h, 367), id);
    }
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32.dll", EntryPoint="SendMessageW", CharSet=CharSet.Unicode)] public static extern IntPtr SendText(IntPtr h, uint m, IntPtr w, string text);
    [DllImport("shell32.dll")] static extern UIntPtr SHAppBarMessage(uint message, ref AppBarData data);
    public static uint TaskbarState() {
        var data = new AppBarData { Size = (uint)Marshal.SizeOf(typeof(AppBarData)) };
        return SHAppBarMessage(0x00000004, ref data).ToUInt32();
    }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, Enumerator callback, IntPtr extra);
    [DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr h);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr h);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process, uint flags);
    [DllImport("user32.dll")] public static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] public static extern bool GetMenuItemRect(IntPtr h, IntPtr menu, uint item, out Rect r);
    [DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr window, string name);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetMenuString(IntPtr menu, uint position, StringBuilder text, int max, uint flags);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section, string key, int fallback, string path);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] static extern uint GetPrivateProfileString(string section, string key, string fallback, StringBuilder value, uint size, string path);
    public static string ReadIni(string path, string section, string key) {
        var value = new StringBuilder(32768);
        GetPrivateProfileString(section, key, "", value, (uint)value.Capacity, path);
        return value.ToString();
    }
    [DllImport("psapi.dll", SetLastError=true)] static extern bool QueryWorkingSet(IntPtr process, IntPtr buffer, int bytes);
    [DllImport("psapi.dll", SetLastError=true)] static extern bool EnumProcessModules(IntPtr process, [Out] IntPtr[] modules, int bytes, out int needed);
    [DllImport("psapi.dll", EntryPoint="GetModuleBaseNameW", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern uint GetModuleBaseName(IntPtr process, IntPtr module, StringBuilder name, uint size);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleBitmap(IntPtr dc, int w, int h);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr obj);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr obj);
    [DllImport("gdi32.dll")] static extern int GetDIBits(IntPtr dc, IntPtr bitmap, uint start, uint lines, byte[] data, ref BitmapInfo info, uint usage);
    [DllImport("gdi32.dll", CharSet=CharSet.Unicode)] static extern bool GetTextExtentPoint32(IntPtr dc, string text, int count, out Size size);
    public static int CaptionWidth(IntPtr window) {
        var text = new StringBuilder(1024); GetWindowText(window, text, text.Capacity);
        IntPtr dc = GetDC(window);
        IntPtr font = SendMessage(window, 0x0031, IntPtr.Zero, IntPtr.Zero);
        IntPtr previous = SelectObject(dc, font);
        try {
            Size size;
            if (!GetTextExtentPoint32(dc, text.ToString(), text.Length, out size)) throw new Exception("Could not measure caption");
            return size.Width;
        } finally { SelectObject(dc, previous); ReleaseDC(window, dc); }
    }
    public static IntPtr Find(int pid, string name) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((h, extra) => {
            uint p; GetWindowThreadProcessId(h, out p);
            if (p == (uint)pid) {
                var text = new StringBuilder(256); GetClassName(h, text, text.Capacity);
                if (text.ToString() == name) { result = h; return false; }
            }
            return true;
        }, IntPtr.Zero);
        return result;
    }
    public static int[] VisibleControls(IntPtr parent) {
        var result = new List<int>();
        IntPtr viewport = NativeGetDlgItem(parent, 367);
        Rect clip;
        GetWindowRect(viewport, out clip);
        EnumChildWindows(parent, (h, extra) => {
            int id = GetDlgCtrlID(h);
            if (id == 366 || id == 367 || !IsWindowVisible(h)) return true;
            if (GetParent(h) == parent) result.Add(id);
            else if (GetParent(h) == viewport) {
                Rect bounds;
                if (GetWindowRect(h, out bounds) && bounds.Top >= clip.Top && bounds.Bottom <= clip.Bottom) result.Add(id);
            }
            return true;
        }, IntPtr.Zero);
        return result.ToArray();
    }
    public static IntPtr LastVisibleEdit(IntPtr parent) {
        IntPtr result = IntPtr.Zero;
        EnumChildWindows(parent, (h, extra) => {
            var name = new StringBuilder(64); GetClassName(h, name, name.Capacity);
            if (IsWindowVisible(h) && name.ToString() == "Edit") result = h;
            return true;
        }, IntPtr.Zero);
        return result;
    }
    public static long PrivateWorkingSet(IntPtr process, long workingSet) {
        int bytes = checked((int)((workingSet / Environment.SystemPageSize + 4096) * IntPtr.Size));
        for (int attempt = 0; attempt < 4; attempt++, bytes *= 2) {
            IntPtr buffer = Marshal.AllocHGlobal(bytes);
            try {
                if (QueryWorkingSet(process, buffer, bytes)) {
                    long count = Marshal.ReadIntPtr(buffer).ToInt64(), pages = 0;
                    for (long i = 0; i < count; i++) {
                        long flags = Marshal.ReadIntPtr(buffer, checked((int)((i + 1) * IntPtr.Size))).ToInt64();
                        if ((flags & 0x100) == 0) pages++;
                    }
                    return pages * Environment.SystemPageSize;
                }
                if (Marshal.GetLastWin32Error() != 24) throw new System.ComponentModel.Win32Exception();
            } finally { Marshal.FreeHGlobal(buffer); }
        }
        throw new Exception("Working set query did not stabilize");
    }
    public static bool HasModule(IntPtr process, string target) {
        var modules = new IntPtr[1024]; int needed;
        if (!EnumProcessModules(process, modules, modules.Length * IntPtr.Size, out needed)) throw new System.ComponentModel.Win32Exception();
        int count = Math.Min(modules.Length, needed / IntPtr.Size);
        for (int i = 0; i < count; i++) {
            var name = new StringBuilder(260);
            if (GetModuleBaseName(process, modules[i], name, (uint)name.Capacity) != 0 &&
                String.Equals(name.ToString(), target, StringComparison.OrdinalIgnoreCase)) return true;
        }
        return false;
    }
    public static void Capture(IntPtr window, string path) {
        Rect r; GetWindowRect(window, out r);
        int width = r.Right - r.Left, height = r.Bottom - r.Top;
        IntPtr screen = GetDC(IntPtr.Zero), dc = CreateCompatibleDC(screen);
        IntPtr bitmap = CreateCompatibleBitmap(screen, width, height), previous = SelectObject(dc, bitmap);
        try {
            if (!PrintWindow(window, dc, 2)) throw new Exception("PrintWindow failed");
            SelectObject(dc, previous);
            var info = new BitmapInfo { Size = 40, Width = width, Height = height, Planes = 1, BitCount = 32 };
            byte[] pixels = new byte[checked(width * height * 4)];
            if (GetDIBits(dc, bitmap, 0, (uint)height, pixels, ref info, 0) != height) throw new Exception("GetDIBits failed");
            using (var writer = new BinaryWriter(File.Create(path))) {
                writer.Write((ushort)0x4d42); writer.Write(54 + pixels.Length); writer.Write(0); writer.Write(54);
                writer.Write(40); writer.Write(width); writer.Write(height); writer.Write((ushort)1); writer.Write((ushort)32);
                writer.Write(0); writer.Write(pixels.Length); writer.Write(0); writer.Write(0); writer.Write(0); writer.Write(0);
                writer.Write(pixels);
            }
        } finally {
            SelectObject(dc, previous); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(IntPtr.Zero, screen);
        }
    }
}
'@
}

function Send($window, [uint32]$message, [long]$wparam = 0, [long]$lparam = 0) {
    [WinDockSettingsProbe]::SendMessage($window, $message, [IntPtr]$wparam, [IntPtr]$lparam)
}
function Click($window, [int]$id) {
    $control = [WinDockSettingsProbe]::GetDlgItem($window, $id)
    if ($control -eq [IntPtr]::Zero) { throw "Control $id not found." }
    [void](Send $control 0x00f5)
}
function Track($window, [int]$id, [int]$value, [int]$notification = 4) {
    $control = [WinDockSettingsProbe]::GetDlgItem($window, $id)
    [void](Send $control 0x0405 1 $value)
    [void](Send $window 0x0114 $notification $control.ToInt64())
}
function Assert($condition, [string]$description) {
    if (!$condition) { throw $description }
    $script:checks++
}
function Assert-BorderControl($panel, [string]$language) {
    $control = [WinDockSettingsProbe]::GetDlgItem($panel,290)
    Assert ([WinDockSettingsProbe]::IsWindowVisible($control)) 'Border opacity slider is missing.'
    Assert ((Send $control 0x0401).ToInt64() -eq 0 -and (Send $control 0x0402).ToInt64() -eq 100) 'Border opacity range must be 0-100.'
    $label = [Text.StringBuilder]::new(256)
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,291),$label,$label.Capacity)
    $expected = if ($language -eq 'zh') { '边框不透明度' } else { 'Border opacity' }
    Assert ($label.ToString() -eq $expected) 'Border opacity label does not match the interface language.'
}
function Assert-PanelLayout($panel, [string]$stage) {
    $client = [WinDockSettingsProbe+Rect]::new()
    $window = [WinDockSettingsProbe+Rect]::new()
    [void][WinDockSettingsProbe]::GetClientRect($panel, [ref]$client)
    [void][WinDockSettingsProbe]::GetWindowRect($panel, [ref]$window)
    $scale = [WinDockSettingsProbe]::GetDpiForWindow($panel) / 96.0
    $captionHeight = 56
    Assert ([Math]::Abs($client.Right / $scale - 752) -le 1 -and [Math]::Abs($client.Bottom / $scale - 520) -le 1) "$stage panel does not have the default 752 x 520 DIP layout."
    $frame = (($window.Right - $window.Left) - $client.Right) / 2
    $frameTop = (($window.Bottom - $window.Top) - $client.Bottom) - $frame
    $close = [WinDockSettingsProbe]::GetDlgItem($panel, 2)
    $closeBounds = [WinDockSettingsProbe+Rect]::new()
    Assert ([WinDockSettingsProbe]::IsWindowVisible($close) -and [WinDockSettingsProbe]::GetWindowRect($close, [ref]$closeBounds)) "$stage close button is missing."
    $captionTop = $window.Top + $frameTop
    $closeInset = ($window.Right - $frame - $closeBounds.Right) / $scale
    Assert ($closeBounds.Top -gt $captionTop -and $closeBounds.Bottom -lt $captionTop + $captionHeight * $scale -and
        [Math]::Abs($closeInset - 10) -le 1) "$stage close button is outside the upper-right title bar."
    $contentRight = $window.Right - $frame - 24 * $scale
    $title = [WinDockSettingsProbe+Rect]::new()
    $footer = [WinDockSettingsProbe+Rect]::new()
    [void][WinDockSettingsProbe]::GetWindowRect([WinDockSettingsProbe]::GetDlgItem($panel,234), [ref]$title)
    [void][WinDockSettingsProbe]::GetWindowRect([WinDockSettingsProbe]::GetDlgItem($panel,243), [ref]$footer)
    Assert ($title.Top -eq $captionTop -and [Math]::Abs($title.Bottom - $captionTop - $captionHeight * $scale) -le 1) "$stage title is outside the fixed header."
    $titlePoint = (([int](($title.Top + $title.Bottom) / 2)) -shl 16) -bor (($title.Left + 8) -band 0xffff)
    Assert ((Send $panel 0x84 0 $titlePoint).ToInt32() -eq 2) "$stage title is not draggable."
    $previousBottom = $title.Bottom
    foreach ($id in @(200,207,208,209,201,202,205,204)) {
        $bounds = [WinDockSettingsProbe+Rect]::new()
        [void][WinDockSettingsProbe]::GetWindowRect([WinDockSettingsProbe]::GetDlgItem($panel,$id), [ref]$bounds)
        Assert ($bounds.Right -lt $title.Left -and $bounds.Top -gt $previousBottom) "$stage navigation $id is not stacked in the left sidebar."
        if ($id -in @(200,201,205)) {
            Assert ($bounds.Top - $previousBottom -ge 28 * $scale) "$stage navigation $id overlaps its group label."
        }
        $previousBottom = $bounds.Bottom
    }
    foreach ($id in @(203,240)) {
        Assert ([WinDockSettingsProbe]::GetDlgItem($panel,$id) -eq [IntPtr]::Zero) "$stage still has a redundant navigation or close button ($id)."
    }
    $lastNav = [WinDockSettingsProbe]::GetDlgItem($panel,204)
    # Header actions precede page controls. The status bar switch (387) also appears on Dock, after slider 210.
    foreach ($id in @(241,257,258,337,357,210,387,318,264,330,353)) {
        $entry = [WinDockSettingsProbe]::GetDlgItem($panel,$id)
        if (![WinDockSettingsProbe]::IsWindowEnabled($entry)) { continue }
        Assert ([WinDockSettingsProbe]::GetNextDlgTabItem($panel,$lastNav,$false) -eq $entry) "$stage Tab skips the first action ($id) after navigation."
        Assert ([WinDockSettingsProbe]::GetNextDlgTabItem($panel,$entry,$true) -eq $lastNav) "$stage Shift+Tab does not return to navigation."
        break
    }
    $content = @()
    foreach ($id in [WinDockSettingsProbe]::VisibleControls($panel)) {
        $bounds = [WinDockSettingsProbe+Rect]::new()
        [void][WinDockSettingsProbe]::GetWindowRect([WinDockSettingsProbe]::GetDlgItem($panel,$id), [ref]$bounds)
        $toggles = @(213,245,248,250,265,280,300,330,353,371,381,383,384,386,387,398,403,421,425)
        $captions = @(200,201,202,204,205,206,207,208,215,216,219,234,241,242,246,252,253,254,255,256,257,258,271,272,273,310,311,312,314,316,318,332,333,334,336,337,338,339,343,344,345,346,349,350,351,352,354,355,356,357,365,372,373,374,375,376,377,378,379,380,382,385,389,390,391,394,411,413,415,418,419,420) + $toggles
        if ($id -in $captions) {
            $inset = if ($id -ge 200 -and $id -le 209) { 46 } elseif ($id -in $toggles) { 53 } elseif ($id -in @(255,256)) { 92 } elseif ($id -in @(219,394)) { 32 } elseif ($id -in @(234,312)) { 0 } else { 2 }
            $captionWidth = [WinDockSettingsProbe]::CaptionWidth([WinDockSettingsProbe]::GetDlgItem($panel,$id))
            Assert ($captionWidth -le $bounds.Right - $bounds.Left - $inset * $scale) "$stage caption $id is clipped in the compact layout."
        }
        if ($id -lt 210 -or $id -eq 243) { continue }
        if ($id -in @(241,257,258,316,337,357)) {
            Assert ($bounds.Top -gt $title.Top -and $bounds.Bottom -lt $title.Bottom -and $bounds.Right -lt $closeBounds.Left) "$stage header button $id crosses the title bar or close button."
            $point = (([int](($bounds.Top + $bounds.Bottom) / 2)) -shl 16) -bor (($bounds.Left + 8) -band 0xffff)
            Assert ((Send $panel 0x84 0 $point).ToInt32() -eq 1) "$stage header button $id starts a window drag."
        } elseif ($id -ne 234) {
            Assert ($bounds.Top -ge $title.Bottom) "$stage control $id crosses the fixed header."
        }
        Assert ($bounds.Left -ge $title.Left -and $bounds.Bottom -lt $footer.Top -and $bounds.Right -le $contentRight + 1) "$stage control $id crosses the sidebar, right margin, or footer."
        foreach ($other in $content) {
            $intersects = $bounds.Left -lt $other.bounds.Right -and $bounds.Right -gt $other.bounds.Left -and
                $bounds.Top -lt $other.bounds.Bottom -and $bounds.Bottom -gt $other.bounds.Top
            Assert (!$intersects) "$stage controls $id and $($other.id) overlap."
        }
        $content += [pscustomobject]@{ id = $id; bounds = $bounds }
    }
    $list = [WinDockSettingsProbe]::GetDlgItem($panel,270)
    if ($list -ne [IntPtr]::Zero -and [WinDockSettingsProbe]::IsWindowVisible($list)) {
        $listClient = [WinDockSettingsProbe+Rect]::new()
        [void][WinDockSettingsProbe]::GetClientRect($list, [ref]$listClient)
        $rowHeight = (Send $list 0x01a1 0).ToInt64()
        Assert ([Math]::Abs($rowHeight / $scale - 44) -le 1) "$stage app rows are not 44 DIP high."
        Assert ([Math]::Floor($listClient.Bottom / $rowHeight) -ge 5) "$stage app list shows fewer than five full rows."
    }
}
function Assert-ShortcutControls($panel, [int]$page, [string]$language) {
    $ids = switch ($page) {
        5 { @(378,379,380,381) }
        7 { @(332,333,334,383) }
        8 { @(354,355,356,384) }
        default { return }
    }
    foreach ($id in $ids) {
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,$id))) "Shortcut control $id is missing from page $page."
    }
    $toggle = [WinDockSettingsProbe]::GetDlgItem($panel,$ids[-1])
    $label = [Text.StringBuilder]::new(128)
    [void][WinDockSettingsProbe]::GetWindowText($toggle,$label,$label.Capacity)
    $expected = if ($language -eq 'zh') { '双击快捷键唤起' } else { 'Double-press shortcut' }
    Assert ($label.ToString() -eq $expected) "Shortcut mode text on page $page does not match the interface language."
    if ($page -eq 8) {
        foreach ($limit in @(@(412,'ClipboardRetentionDays',30), @(414,'ClipboardRetentionMiB',500))) {
            $id, $key, $value = $limit
            $combo = [WinDockSettingsProbe]::GetDlgItem($panel, $id)
            Assert ([WinDockSettingsProbe]::IsWindowVisible($combo) -and (Send $combo 0x146).ToInt32() -eq 5) "Missing $key choices."
            $initial = if ($language -eq 'zh') { 0 } else { 2 }
            $choice = 2 - $initial
            Assert ((Send $combo 0x147).ToInt32() -eq $initial) "Unexpected $key after loading the clipboard page."
            [void](Send $combo 0x14e $choice)
            [void](Send $panel 0x111 ($id -bor (9 -shl 16)) $combo.ToInt64())
            $expected = if ($choice) { $value } else { 0 }
            Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock', $key, -1, $config) -eq $expected) "$key did not persist."
        }
        $position = [WinDockSettingsProbe]::GetDlgItem($panel, 416)
        $positionLabel = [Text.StringBuilder]::new(128)
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel, 415), $positionLabel, $positionLabel.Capacity)
        $expectedPositionLabel = if ($language -eq 'zh') { '弹出位置' } else { 'Popup position' }
        Assert ($positionLabel.ToString() -eq $expectedPositionLabel -and (Send $position 0x146).ToInt32() -eq 5) 'Clipboard position offers five localized choices.'
        $initialPosition = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'ClipboardPosition', 3, $config)
        Assert ((Send $position 0x147).ToInt32() -eq $initialPosition) 'Clipboard position loads the saved choice, defaulting to bottom right.'
        foreach ($choice in 0..4) {
            [void](Send $position 0x14e $choice)
            [void](Send $panel 0x111 (416 -bor (9 -shl 16)) $position.ToInt64())
            Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'ClipboardPosition', -1, $config) -eq $choice) "Clipboard position $choice did not persist."
        }
    }
}
function Assert-CombinedAppearance($panel) {
    foreach ($id in @(211,290,212,252,253,254,214,219,215,216)) {
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,$id))) "Combined Appearance page is missing control $id."
    }
}
function Assert-SolidPanel($panel, [int]$mode) {
    $path = Join-Path $outputFolder "settings-material-$mode.bmp"
    [WinDockSettingsProbe]::Capture($panel, $path)
    Add-Type -AssemblyName System.Drawing
    $image = [Drawing.Bitmap]::new($path)
    try {
        $client = [WinDockSettingsProbe+Rect]::new()
        [void][WinDockSettingsProbe]::GetClientRect($panel, [ref]$client)
        $side = ($image.Width - $client.Right) / 2
        $top = $image.Height - $client.Bottom - $side
        foreach ($point in @(@(192,84),@(192,416),@(742,84),@(742,416),@(4,70),@(4,416))) {
            $x = [int]($side + $point[0] * $dpi / 96)
            $y = [int]($top + ($point[1] + 56) * $dpi / 96)
            $color = $image.GetPixel($x,$y).ToArgb() -band 0xffffff
            $expected = if ([Windows.Forms.SystemInformation]::HighContrast) { [Drawing.SystemColors]::Window.ToArgb() -band 0xffffff } elseif ($point[0] -eq 4) { 0xe8f0f5 } else { 0xf5f7fa }
            Assert ($color -eq $expected) "Dock material $mode changed the solid panel surface at $($point[0]),$($point[1])."
        }
    } finally { $image.Dispose() }
}
function Read-PinTargets {
    $count = [WinDockSettingsProbe]::GetPrivateProfileInt('Pins', 'Count', 0, $pinsConfig)
    for ($index = 0; $index -lt $count; $index++) {
        [WinDockSettingsProbe]::ReadIni($pinsConfig, "Item$index", 'Target')
    }
}
function Assert-ListIcons($panel, [string]$stage) {
    Add-Type -AssemblyName System.Drawing
    $list = [WinDockSettingsProbe]::GetDlgItem($panel,270)
    $listBounds = [WinDockSettingsProbe+Rect]::new()
    $panelBounds = [WinDockSettingsProbe+Rect]::new()
    [void][WinDockSettingsProbe]::GetWindowRect($list,[ref]$listBounds)
    [void][WinDockSettingsProbe]::GetWindowRect($panel,[ref]$panelBounds)
    $scale = [WinDockSettingsProbe]::GetDpiForWindow($panel) / 96.0
    $bmp = Join-Path $outputFolder "settings-icons-$stage.bmp"
    $ready = $false
    foreach ($attempt in 1..50) {
        [WinDockSettingsProbe]::Capture($panel,$bmp)
        $image = [Drawing.Bitmap]::new($bmp)
        try {
            foreach ($row in 0..2) {
                $colors = [Collections.Generic.HashSet[int]]::new()
                $ink = 0
                $x = [int]($listBounds.Left - $panelBounds.Left + 10 * $scale)
                $y = [int]($listBounds.Top - $panelBounds.Top + ($row * 44 + 8) * $scale)
                $size = [int](28 * $scale)
                for ($dy = 0; $dy -lt $size; $dy++) {
                    for ($dx = 0; $dx -lt $size; $dx++) {
                        $color = $image.GetPixel($x + $dx,$y + $dy).ToArgb() -band 0xffffff
                        if ($color -notin @(0xffffff,0xdcf1f6)) { [void]$colors.Add($color); $ink++ }
                    }
                }
                # A flat app logo can use very few colors; filled icon area
                # distinguishes it from the thin temporary navigation symbol.
                if ($colors.Count -gt 8 -and $ink -gt 180 * $scale * $scale) { $ready = $true; break }
            }
            if ($ready) { $image.Save((Join-Path $outputFolder "settings-icons-$stage.png"),[Drawing.Imaging.ImageFormat]::Png) }
        } finally { $image.Dispose() }
        if ($ready) { break }
        Start-Sleep -Milliseconds 100
    }
    Assert $ready "$stage list did not render a full app icon in its icon column."
}
function Move-MenuSelection($popup, $menu, [int]$key, [int]$row) {
    Assert ([WinDockSettingsProbe]::PostMessage($popup,0x0100,[IntPtr]::new($key),[IntPtr]::Zero)) 'Could not post menu navigation key.'
    Wait-DockTestState {
        $state = [WinDockSettingsProbe]::GetMenuState($menu,$row,0x0400)
        if ($state -eq [uint32]::MaxValue) { throw "Menu closed before row $row could be selected." }
        ($state -band 0x0080) -ne 0
    } "Menu key $key did not select row $row."
}
function Open-AppSourceMenu($panel) {
    $button = [WinDockSettingsProbe]::GetDlgItem($panel,316)
    Assert ([WinDockSettingsProbe]::IsWindowVisible($button)) 'Add apps button is missing or hidden.'
    Wait-DockTestState { [WinDockSettingsProbe]::IsWindowEnabled($button) } 'Add apps button remained disabled after scanning.'
    Assert ([WinDockSettingsProbe]::PostMessage($button,0x00f5,[IntPtr]::Zero,[IntPtr]::Zero)) 'Could not click Add apps.'
    foreach ($attempt in 1..50) {
        Start-Sleep -Milliseconds 50
        $popup = [WinDockSettingsProbe]::Find($process.Id,'#32768')
        if ([WinDockSettingsProbe]::IsWindowVisible($popup)) {
            $menu = Send $popup 0x01e1
            Assert ([WinDockSettingsProbe]::GetMenuItemCount($menu) -eq 2) 'Add apps must offer exactly two scan sources.'
            $language = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Language',0,$config)
            $expected = if ($language -eq 1) { @('扫描开始菜单','扫描自定义目录...') } else { @('Scan Start menu','Scan folder...') }
            foreach ($index in 0..1) {
                $label = [Text.StringBuilder]::new(256)
                [void][WinDockSettingsProbe]::GetMenuString($menu,$index,$label,$label.Capacity,0x0400)
                Assert ($label.ToString() -eq $expected[$index]) 'Application source menu is not localized or ordered correctly.'
            }
            $bitmap = Join-Path $outputFolder "add-apps-menu-$language.bmp"
            [WinDockSettingsProbe]::Capture($popup,$bitmap)
            $image = [Drawing.Bitmap]::new($bitmap)
            try { $image.Save((Join-Path $outputFolder "add-apps-menu-$language.png"),[Drawing.Imaging.ImageFormat]::Png) }
            finally { $image.Dispose() }
            return $popup
        }
    }
    throw 'Application source menu did not open.'
}
function Select-AppSource($panel,[int]$row) {
    $popup = Open-AppSourceMenu $panel
    $menu = Send $popup 0x01e1
    foreach ($index in 0..$row) {
        Move-MenuSelection $popup $menu 0x28 $index
    }
    [void][WinDockSettingsProbe]::PostMessage($popup,0x0100,[IntPtr]::new(0x0d),[IntPtr]::Zero)
    Wait-DockTestState { ![WinDockSettingsProbe]::IsWindowVisible($popup) } 'Application source menu did not close.'
    if ($row -eq 0) {
        Wait-DockTestState {
            [WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,311)) -and
                ![WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,271))
        } 'Settings did not finish switching from pinned apps to scan results.'
    }
}
function Open-ScanDirectoryPicker($panel) {
    Select-AppSource $panel 1
    foreach ($attempt in 1..50) {
        Start-Sleep -Milliseconds 100
        $picker = [WinDockSettingsProbe]::Find($process.Id,'#32770')
        if ($picker -ne [IntPtr]::Zero) { return $picker }
    }
    throw 'Application directory picker did not open.'
}
function Wait-AppScan($panel, [string]$sourceDirectory = '') {
    foreach ($attempt in 1..300) {
        $caption = [Text.StringBuilder]::new(128)
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,310),$caption,$caption.Capacity)
        $source = [Text.StringBuilder]::new(32768)
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,235),$source,$source.Capacity)
        if ($caption.ToString() -in @('Scan again','重新扫描') -and
            (!$sourceDirectory -or $source.ToString().Contains($sourceDirectory))) { return }
        Start-Sleep -Milliseconds 100
    }
    throw 'Application scan did not complete in 30 seconds.'
}
function Wait-AppResultCount($list, [long]$expected) {
    foreach ($attempt in 1..100) {
        if ((Send $list 0x018b).ToInt64() -eq $expected) { return }
        Start-Sleep -Milliseconds 30
    }
    throw "Application result count did not become $expected."
}
function Test-CustomDirectoryScan($panel, [string]$language) {
    $list = [WinDockSettingsProbe]::GetDlgItem($panel,270)
    $originalCount = (Send $list 0x018b).ToInt64()
    $customDirectory = Join-Path $outputFolder "custom-apps-$language-$PID"
    [void][IO.Directory]::CreateDirectory($customDirectory)
    $portable = Join-Path $customDirectory "WinDock 自定义目录测试 $language.exe"
    [IO.File]::Copy($exe,$portable)
    try {
        $picker = Open-ScanDirectoryPicker $panel
        $label = [Text.StringBuilder]::new(256)
        $expectedPickerTitle = if ($language -eq 'zh') { '选择要扫描的程序目录' } else { 'Choose an application folder to scan' }
        Wait-DockTestState {
            [void][WinDockSettingsProbe]::GetWindowText($picker,$label,$label.Capacity)
            $label.ToString() -eq $expectedPickerTitle
        } 'Directory picker did not finish applying its localized title.'
        [void][WinDockSettingsProbe]::GetWindowText($picker,$label,$label.Capacity)
        Assert ($label.ToString() -eq $(if ($language -eq 'zh') { '选择要扫描的程序目录' } else { 'Choose an application folder to scan' })) 'Directory picker title is not localized.'
        [void][WinDockSettingsProbe]::PostMessage($picker,0x0111,[IntPtr]::new(2),[IntPtr]::Zero)
        foreach ($attempt in 1..50) {
            Start-Sleep -Milliseconds 100
            if ([WinDockSettingsProbe]::Find($process.Id,'#32770') -eq [IntPtr]::Zero) { break }
        }
        Assert ((Send $list 0x018b).ToInt64() -eq $originalCount) 'Canceling the directory picker changed the pinned list.'
        $picker = Open-ScanDirectoryPicker $panel
        $edit = [IntPtr]::Zero
        foreach ($attempt in 1..30) {
            $edit = [WinDockSettingsProbe]::LastVisibleEdit($picker)
            if ($edit -ne [IntPtr]::Zero) { break }
            Start-Sleep -Milliseconds 100
        }
        Assert ($edit -ne [IntPtr]::Zero) 'Directory picker has no editable folder path.'
        [void][WinDockSettingsProbe]::SendText($edit,0x000c,[IntPtr]::Zero,$customDirectory)
        [void][WinDockSettingsProbe]::PostMessage($picker,0x0111,[IntPtr]::new(1),[IntPtr]::Zero)
        foreach ($attempt in 1..50) {
            Start-Sleep -Milliseconds 100
            if ([WinDockSettingsProbe]::Find($process.Id,'#32770') -eq [IntPtr]::Zero) { break }
            if ($attempt -eq 15) { [void][WinDockSettingsProbe]::PostMessage($picker,0x0111,[IntPtr]::new(1),[IntPtr]::Zero) }
        }
        Assert ([WinDockSettingsProbe]::Find($process.Id,'#32770') -eq [IntPtr]::Zero) 'Directory picker did not accept the selected folder.'
        Wait-AppScan $panel $customDirectory
        $customCount = (Send $list 0x018b).ToInt64()
        Assert ($customCount -eq 1) "Custom directory scan must contain only the chosen portable executable (found $customCount)."
        $label.Clear() | Out-Null
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,235),$label,$label.Capacity)
        Assert ($label.ToString().Contains($customDirectory)) 'Custom scan did not display its source directory.'
        Assert-PanelLayout $panel "Custom directory $language"
        Assert-ListIcons $panel "custom-directory-$language"
        Click $panel 310
        Wait-AppScan $panel
        Assert ((Send $list 0x018b).ToInt64() -eq 1) 'Rescanning did not reuse the chosen custom directory.'
        Click $panel 314
        Assert (@(Read-PinTargets) -contains $portable) 'Custom directory application was not saved as a pin.'
        Click $panel 311
        Assert ((Send $list 0x018b).ToInt64() -eq $originalCount + 1) 'Returning from a custom scan did not preserve the new pin.'
        Click $panel 273
        Assert (@(Read-PinTargets).Count -eq $originalCount) 'Could not remove the custom directory test pin.'
        Select-AppSource $panel 0
        Wait-AppScan $panel
        $search = [WinDockSettingsProbe]::GetDlgItem($panel,313)
        [void][WinDockSettingsProbe]::SendText($search,0x000c,[IntPtr]::Zero,'WinDock 自定义目录测试')
        Wait-AppResultCount $list 0
        Assert ((Send $list 0x018b).ToInt64() -eq 0) 'Default Start menu scan included an app from a previously chosen custom directory.'
        Click $panel 311
    } finally {
        $picker = [WinDockSettingsProbe]::Find($process.Id,'#32770')
        if ($picker -ne [IntPtr]::Zero) { [void][WinDockSettingsProbe]::PostMessage($picker,0x0111,[IntPtr]::new(2),[IntPtr]::Zero) }
        [IO.File]::Delete($portable)
        [IO.Directory]::Delete($customDirectory)
    }
}
function Test-InstalledAppScan($panel, [string]$language) {
    Click $panel 200
    Click $panel 255
    $list = [WinDockSettingsProbe]::GetDlgItem($panel,270)
    $originalCount = (Send $list 0x018b).ToInt64()
    $scan = [WinDockSettingsProbe]::GetDlgItem($panel,310)
    $label = [Text.StringBuilder]::new(256)
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,316),$label,$label.Capacity)
    Assert ($label.ToString() -eq $(if ($language -eq 'zh') { '添加应用...' } else { 'Add apps...' })) 'Add apps button localization is incorrect.'
    Assert (![WinDockSettingsProbe]::IsWindowVisible($scan)) 'Rescan should only appear while viewing scan results.'
    Assert ([WinDockSettingsProbe]::GetDlgItem($panel,315) -eq [IntPtr]::Zero) 'Custom directory must be inside Add apps, not a separate button.'
    $popup = Open-AppSourceMenu $panel
    [void][WinDockSettingsProbe]::PostMessage($popup,0x0100,[IntPtr]::new(0x1b),[IntPtr]::Zero)
    Start-Sleep -Milliseconds 150
    Assert ((Send $list 0x018b).ToInt64() -eq $originalCount) 'Canceling Add apps changed the pinned list.'
    $samples.Add((Memory "before_installed_scan_$language"))
    Select-AppSource $panel 0
    Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,311))) 'Scan mode has no return button.'
    Assert (![WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,271))) 'Reorder controls must be hidden while browsing installed apps.'
    Wait-AppScan $panel
    Assert ([WinDockSettingsProbe]::IsWindowEnabled($scan)) 'Installed application scan did not complete in 30 seconds.'
    $samples.Add((Memory "installed_scan_ready_$language"))
    Assert-PanelLayout $panel "Installed apps $language"
    $found = (Send $list 0x018b).ToInt64()
    Assert ($found -gt 0) 'No installed applications were detected on this PC.'
    Assert-ListIcons $panel "installed-$language"
    [void](Send $list 0x0197 ([Math]::Max(0,$found - 4)))
    Assert-ListIcons $panel "installed-scrolled-$language"
    [void](Send $list 0x0197 0)
    $samples.Add((Memory "installed_icons_exercised_$language"))
    $search = [WinDockSettingsProbe]::GetDlgItem($panel,313)
    [void][WinDockSettingsProbe]::SendText($search,0x000c,[IntPtr]::Zero,'WinDock-no-such-app-扫描-test-390175')
    Wait-AppResultCount $list 0
    Assert ((Send $list 0x018b).ToInt64() -eq 0) 'Search must filter out nonmatching apps.'
    Assert (![WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,314))) 'Pin button must be disabled without a selection.'
    [void][WinDockSettingsProbe]::SendText($search,0x000c,[IntPtr]::Zero,'')
    Wait-AppResultCount $list $found
    Assert ((Send $list 0x018b).ToInt64() -eq $found) 'Clearing search must restore scan results.'
    $selected = -1
    for ($index = 0; $index -lt $found; $index++) {
        [void](Send $list 0x0186 $index)
        [void](Send $panel 0x0111 (270 -bor (1 -shl 16)) $list.ToInt64())
        if ([WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,314))) { $selected = $index; break }
    }
    Assert ($selected -ge 0) 'No unpinned application is available (this check requires a free pin slot).'
    Click $panel 314
    Assert (@(Read-PinTargets).Count -eq $originalCount + 1) 'Pinning a scanned app did not save the new entry.'
    Assert (@(Read-PinTargets)[-1] -eq '::{645FF040-5081-101B-9F08-00AA002F954E}') 'Scanned app was not inserted before the rightmost Recycle Bin.'
    Assert (![WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,314))) 'An already pinned app must not be addable again.'
    $label.Clear() | Out-Null
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,314),$label,$label.Capacity)
    Assert ($label.ToString() -eq $(if ($language -eq 'zh') { '已固定' } else { 'Already pinned' })) 'Already-pinned status is not localized.'
    [void](Send $panel 0x0111 (270 -bor (2 -shl 16)) $list.ToInt64())
    Assert (@(Read-PinTargets).Count -eq $originalCount + 1) 'Double-click added a duplicate pin.'
    $bmp = Join-Path $outputFolder "settings-installed-apps-$language.bmp"
    [WinDockSettingsProbe]::Capture($panel,$bmp)
    Add-Type -AssemblyName System.Drawing
    $image = [Drawing.Bitmap]::new($bmp)
    try { $image.Save((Join-Path $outputFolder "settings-installed-apps-$language.png"),[Drawing.Imaging.ImageFormat]::Png) }
    finally { $image.Dispose() }
    Click $panel 311
    Assert ((Send $list 0x018b).ToInt64() -eq $originalCount + 1) 'Returning from scan did not restore the updated pinned list.'
    Assert ([WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,273))) 'The newly scanned pin was not selected for management.'
    Click $panel 273
    Assert (@(Read-PinTargets).Count -eq $originalCount) 'Could not remove the test pin.'
    Test-CustomDirectoryScan $panel $language
    $samples.Add((Memory "custom_scan_exercised_$language"))
    Select-AppSource $panel 0
    Wait-AppScan $panel
    [void](Read-DockMenu -ManagePins)
    Assert (![WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,311))) 'Manage pinned apps must leave scan results and show the pinned list.'
    Assert ((Send $list 0x018b).ToInt64() -eq $originalCount) 'Manage pinned apps did not restore the existing pinned list.'
    Select-AppSource $panel 0
    Click $panel 205
    Click $panel 200
    Click $panel 255
    Wait-AppScan $panel
    Assert ((Send ([WinDockSettingsProbe]::GetDlgItem($panel,270)) 0x018b).ToInt64() -eq $originalCount) 'Completing a background scan after a page switch corrupted the pinned list.'
    Select-AppSource $panel 0
    [void](Send $panel 0x0010)
    $panel = Open-Panel
    Click $panel 200
    Click $panel 255
    Assert ((Send ([WinDockSettingsProbe]::GetDlgItem($panel,270)) 0x018b).ToInt64() -eq $originalCount) 'Closing and reopening settings during a scan changed pins.'
    return $panel
}
function Set-Check($window, [int]$id, [bool]$enabled) {
    $control = [WinDockSettingsProbe]::GetDlgItem($window, $id)
    if (((Send $control 0x00f0).ToInt64() -ne 0) -ne $enabled) { Click $window $id }
}
function Wait-TaskbarFlags([uint32]$expected, [int]$timeoutMilliseconds = 4000) {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    do {
        if (([WinDockSettingsProbe]::TaskbarState() -band 3) -eq $expected) { return $true }
        Start-Sleep -Milliseconds 100
    } while ($watch.ElapsedMilliseconds -lt $timeoutMilliseconds)
    return $false
}
function Memory([string]$stage) {
    $process.Refresh()
    [pscustomobject]@{
        stage = $stage
        working_set = $process.WorkingSet64
        private_working_set = [WinDockSettingsProbe]::PrivateWorkingSet($process.Handle, $process.WorkingSet64)
        private_commit = $process.PrivateMemorySize64
        gdi_objects = [WinDockSettingsProbe]::GetGuiResources($process.Handle, 0)
        user_objects = [WinDockSettingsProbe]::GetGuiResources($process.Handle, 1)
        common_controls_loaded = [WinDockSettingsProbe]::HasModule($process.Handle, 'comctl32.dll')
        color_dialog_loaded = [WinDockSettingsProbe]::HasModule($process.Handle, 'comdlg32.dll')
        handles = $process.HandleCount
    }
}
function Open-Panel {
    [void](Send $main 0x0111 12)
    $panel = [WinDockSettingsProbe]::Find($process.Id, 'WinDock.Settings')
    if ($panel -eq [IntPtr]::Zero) { throw 'Settings panel did not open.' }
    return $panel
}
function Test-HelpPage($panel,[string]$language) {
    Click $panel 204
    foreach ($id in @(318,242)) {
        $button = [WinDockSettingsProbe]::GetDlgItem($panel,$id)
        Assert ([WinDockSettingsProbe]::IsWindowVisible($button)) 'Help and resources must share Help & about.'
        [void][WinDockSettingsProbe]::PostMessage($button,0x00f5,[IntPtr]::Zero,[IntPtr]::Zero)
        $dialog = [IntPtr]::Zero
        foreach ($attempt in 1..50) {
            Start-Sleep -Milliseconds 50
            $dialog = [WinDockSettingsProbe]::Find($process.Id,'#32770')
            if ($dialog -ne [IntPtr]::Zero) { break }
        }
        Assert ($dialog -ne [IntPtr]::Zero) 'Help or resource dialog did not open.'
        $title = [Text.StringBuilder]::new(256)
        [void][WinDockSettingsProbe]::GetWindowText($dialog,$title,$title.Capacity)
        $expected = if ($id -eq 318) { if ($language -eq 'zh') { 'Nuvio 操作帮助' } else { 'Nuvio Help' } } else { if ($language -eq 'zh') { 'Nuvio / 资源占用' } else { 'Nuvio / Resource usage' } }
        Assert ($title.ToString() -eq $expected) 'Help or resource dialog is not localized.'
        $bitmap = Join-Path $outputFolder "help-$language-$id.bmp"
        [WinDockSettingsProbe]::Capture($dialog,$bitmap)
        $image = [Drawing.Bitmap]::new($bitmap)
        try { $image.Save((Join-Path $outputFolder "help-$language-$id.png"),[Drawing.Imaging.ImageFormat]::Png) }
        finally { $image.Dispose() }
        [void][WinDockSettingsProbe]::PostMessage($dialog,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)
        foreach ($attempt in 1..40) {
            Start-Sleep -Milliseconds 50
            if ([WinDockSettingsProbe]::Find($process.Id,'#32770') -eq [IntPtr]::Zero) { break }
        }
        Assert ([WinDockSettingsProbe]::Find($process.Id,'#32770') -eq [IntPtr]::Zero) 'Help or resource dialog did not close.'
    }
}
function Read-DockMenu([switch]$ManagePins) {
    $packedPoint = [IntPtr]::new(1310740)
    [void][WinDockSettingsProbe]::PostMessage($main, 0x007b, [IntPtr]::Zero, $packedPoint)
    $popup = [IntPtr]::Zero
    foreach ($attempt in 1..40) {
        Start-Sleep -Milliseconds 50
        $popup = [WinDockSettingsProbe]::Find($process.Id, '#32768')
        if ([WinDockSettingsProbe]::IsWindowVisible($popup)) { break }
    }
    if (![WinDockSettingsProbe]::IsWindowVisible($popup)) { throw 'Dock context menu did not open.' }
    Assert ([WinDockSettingsProbe]::GetProp($popup, 'WinDock.GlassBackdrop') -eq [IntPtr]::Zero) 'The Dock context menu must be opaque for every Dock material.'
    $menu = [WinDockSettingsProbe]::SendMessage($popup, 0x01e1, [IntPtr]::Zero, [IntPtr]::Zero)
    $labels = [Collections.Generic.List[string]]::new()
    foreach ($index in 0..([WinDockSettingsProbe]::GetMenuItemCount($menu) - 1)) {
        $label = [Text.StringBuilder]::new(256)
        [void][WinDockSettingsProbe]::GetMenuString($menu, $index, $label, $label.Capacity, 0x0400)
        if ($label.Length -gt 0) { $labels.Add($label.ToString()) }
    }
    Assert ($labels.Count -eq 5) 'The global Dock menu should contain exactly five actions.'
    Move-MenuSelection $popup $menu 0x28 0
    Move-MenuSelection $popup $menu 0x28 2
    $menuLanguage = if ($labels -contains 'Settings...') { 'en' } else { 'zh' }
    $menuBitmap = Join-Path $outputFolder "context-menu-$menuLanguage.bmp"
    [WinDockSettingsProbe]::Capture($popup, $menuBitmap)
    Add-Type -AssemblyName System.Drawing, System.Windows.Forms
    $menuImage = [Drawing.Bitmap]::new($menuBitmap)
    try {
        $menuImage.Save((Join-Path $outputFolder "context-menu-$menuLanguage.png"), [Drawing.Imaging.ImageFormat]::Png)
        $scale = [WinDockSettingsProbe]::GetDpiForWindow($popup) / 96.0
        Assert ($menuImage.Width / $scale -lt 240) 'The global Dock menu is too wide.'
        $bounds = [WinDockSettingsProbe+Rect]::new()
        $row = [WinDockSettingsProbe+Rect]::new()
        [void][WinDockSettingsProbe]::GetWindowRect($popup, [ref]$bounds)
        Assert ([WinDockSettingsProbe]::GetMenuItemRect($popup, $menu, 0, [ref]$row)) 'Could not locate the first Dock menu row.'
        $x = $row.Right - $bounds.Left - [int](10 * $scale)
        $y = [int](($row.Top + $row.Bottom) / 2 - $bounds.Top)
        $color = $menuImage.GetPixel($x, $y).ToArgb() -band 0xffffff
        $expected = if ([Windows.Forms.SystemInformation]::HighContrast) { [Drawing.SystemColors]::Menu.ToArgb() -band 0xffffff } else { 0x252525 }
        Assert ($color -eq $expected) 'The Dock context menu did not draw its solid background.'
    }
    finally { $menuImage.Dispose() }
    if ($ManagePins) {
        Move-MenuSelection $popup $menu 0x26 0
        [void][WinDockSettingsProbe]::PostMessage($popup,0x0100,[IntPtr]::new(0x0d),[IntPtr]::Zero)
    } else {
        [void][WinDockSettingsProbe]::PostMessage($popup, 0x0100, [IntPtr]::new(0x1b), [IntPtr]::Zero)
    }
    foreach ($attempt in 1..20) {
        Start-Sleep -Milliseconds 50
        if ([WinDockSettingsProbe]::Find($process.Id, '#32768') -eq [IntPtr]::Zero) { [void](Send $main 0); return @($labels) }
    }
    [void][WinDockSettingsProbe]::PostMessage($main, 0x001f, [IntPtr]::Zero, [IntPtr]::Zero)
    throw 'Dock context menu did not close after Escape.'
}

$profile = New-DockTestProfile $exe $Report
$config = Join-Path $profile 'prototype.ini'
$pinsConfig = Join-Path $profile 'pins.ini'
$savedSystemItems = @{}
$saved = @{}
foreach ($entry in @(@('IconSize',54), @('Opacity',80), @('BorderOpacity',76), @('CornerRadius',19), @('AutoHide',0), @('BackgroundColor',15524572))) {
    $saved[$entry[0]] = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', $entry[0], $entry[1], $config)
}
$saved.Material = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'Material', 1, $config)
$saved.AvoidFullscreen = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'AvoidFullscreen', 1, $config)
$saved.ShowTrayIcon = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'ShowTrayIcon', 1, $config)
$saved.ShowDockClock = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'ShowDockClock', 0, $config)
$saved.DockClockOnLeft = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'DockClockOnLeft', 0, $config)
$saved.DockClockFullWeekday = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'DockClockFullWeekday', 0, $config)
$saved.FollowMouseMonitor = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'FollowMouseMonitor', 1, $config)
$saved.Monitor = [WinDockSettingsProbe]::ReadIni($config, 'Dock', 'Monitor')
$saved.Language = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'Language', 0, $config)
$saved.HideWindowsTaskbar = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'HideWindowsTaskbar', 0, $config)
$saved.TaskbarDockOnly = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock', 'TaskbarDockOnly', 0, $config)
$startupRunPath = 'Software\Microsoft\Windows\CurrentVersion\Run'
$savedStartupValue = $null
$savedStartupKind = $null
$startupKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($startupRunPath)
if ($startupKey) {
    try {
        if ($startupKey.GetValueNames() -contains 'Nuvio') {
            $savedStartupKind = $startupKey.GetValueKind('Nuvio')
            $savedStartupValue = $startupKey.GetValue('Nuvio', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        }
    } finally { $startupKey.Dispose() }
}
$savedStartupEnabled = ($savedStartupKind -in @('String', 'ExpandString')) -and $savedStartupValue.Length -gt 0
$originalTaskbarFlags = [WinDockSettingsProbe]::TaskbarState() -band 3
$checks = 0
$samples = [Collections.Generic.List[object]]::new()
$reopenResources = [Collections.Generic.List[object]]::new()
$outputFolder = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report))
[void][IO.Directory]::CreateDirectory($outputFolder)
$panel = [IntPtr]::Zero
$presets = @(15524572,8286312,3944747,11170872,8677530)
$originalPreset = [Array]::IndexOf($presets, [int]$saved.BackgroundColor)
$main = [IntPtr]::Zero
$process = Start-DockTestProcess $exe $profile
try {
    Wait-DockTestState { [WinDockSettingsProbe]::Find($process.Id, 'WinDock.VisualPrototype') -ne [IntPtr]::Zero } 'Could not find the project Dock window.'
    $main = [WinDockSettingsProbe]::Find($process.Id, 'WinDock.VisualPrototype')
    $samples.Add((Memory 'before_panel'))
    $panel = Open-Panel
    $samples.Add((Memory 'panel_open'))
    Assert ([WinDockSettingsProbe]::GetProp($panel, 'WinDock.GlassBackdrop') -eq [IntPtr]::Zero) 'Settings must always have an opaque background.'
    foreach ($key in @('Opacity','BorderOpacity','BackgroundColor','Material','CornerRadius','IconSize')) {
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock',$key,$saved[$key],$config) -eq $saved[$key]) "Opening opaque settings changed Dock $key."
    }
    $dpi = [WinDockSettingsProbe]::GetDpiForWindow($panel)
    $windowTitle = [Text.StringBuilder]::new(128)
    [void][WinDockSettingsProbe]::GetWindowText($panel, $windowTitle, $windowTitle.Capacity)
    $expectedTitle = if ($saved.Language -eq 1) { 'Nuvio 设置' } else { 'Nuvio Settings' }
    Assert ($windowTitle.ToString() -eq $expectedTitle) 'The saved language was not applied when opening settings.'
    Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel, 210))) 'Default Dock page is missing.'
    Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel, 245))) 'Windows taskbar auto-hide control is missing.'
    foreach ($id in @(246,418,419,420)) {
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,$id))) "Bottom edge control $id is missing."
    }
    foreach ($id in @(371,372,373,374,375,376,377)) {
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,$id))) "Dock clock control $id is missing."
    }
    Assert ((Send ([WinDockSettingsProbe]::GetDlgItem($panel,371)) 0x00f0).ToInt64() -eq $saved.ShowDockClock) 'Dock clock toggle does not reflect its saved preference.'
    $clockLabel = [Text.StringBuilder]::new(128)
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,371),$clockLabel,$clockLabel.Capacity)
    $expectedClockLabel = if ($saved.Language -eq 1) { '显示 Dock 时钟' } else { 'Show Dock clock' }
    Assert ($clockLabel.ToString() -eq $expectedClockLabel) 'Dock clock label does not match the interface language.'
    Assert ([WinDockSettingsProbe]::GetDlgItem($panel, 249) -eq [IntPtr]::Zero) 'The removed Downloads toggle is still present.'
    foreach ($id in @(255,256)) {
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel, $id))) "Dock secondary page button $id is missing."
    }
    Assert (![WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,248))) 'System item controls must be hidden on the Dock page.'
    Click $panel 256
    Assert-PanelLayout $panel 'System items'
    Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,257))) 'System items page has no Back to Dock button.'
    foreach ($id in @(248,250)) {
        $control = [WinDockSettingsProbe]::GetDlgItem($panel, $id)
        Assert ([WinDockSettingsProbe]::IsWindowVisible($control)) "System item control $id is missing."
        $savedSystemItems[$id] = (Send $control 0x00f0).ToInt64() -ne 0
        $controlBounds = [WinDockSettingsProbe+Rect]::new()
        $footerBounds = [WinDockSettingsProbe+Rect]::new()
        [void][WinDockSettingsProbe]::GetWindowRect($control, [ref]$controlBounds)
        [void][WinDockSettingsProbe]::GetWindowRect([WinDockSettingsProbe]::GetDlgItem($panel,243), [ref]$footerBounds)
        Assert ($controlBounds.Bottom -lt $footerBounds.Top) "System item control $id overlaps the footer."
    }
    Click $panel 257
    $taskbarLabel = [Text.StringBuilder]::new(128)
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,245), $taskbarLabel, $taskbarLabel.Capacity)
    $expectedTaskbarLabel = if ($saved.Language -eq 1) { '自动隐藏 Windows 任务栏' } else { 'Automatically hide Windows taskbar' }
    Assert ($taskbarLabel.ToString() -eq $expectedTaskbarLabel) 'The taskbar option label does not match the saved language.'
    foreach ($page in @(0,1,2,6,5,4)) {
        if ($page -eq 6) { Click $panel 200; Click $panel 255 } else { Click $panel (200 + $page) }
        Assert-PanelLayout $panel "Page $page"
        $scrollBar = [WinDockSettingsProbe]::GetDlgItem($panel,366)
        $viewport = [WinDockSettingsProbe]::GetDlgItem($panel,367)
        if ($page -eq 2) {
            Assert ([WinDockSettingsProbe]::IsWindowVisible($scrollBar) -and [WinDockSettingsProbe]::IsWindowVisible($viewport)) 'The long status bar settings page is missing its scroll viewport or scrollbar.'
            $scrollControl = [WinDockSettingsProbe]::GetDlgItem($panel,393)
            $beforeScroll = [WinDockSettingsProbe+Rect]::new()
            $afterScroll = [WinDockSettingsProbe+Rect]::new()
            [void][WinDockSettingsProbe]::GetWindowRect($scrollControl,[ref]$beforeScroll)
            [void](Send $panel 0x0115 1 $scrollBar.ToInt64())
            [void][WinDockSettingsProbe]::GetWindowRect($scrollControl,[ref]$afterScroll)
            $scrollScale = [WinDockSettingsProbe]::GetDpiForWindow($panel) / 96.0
            Assert ([Math]::Abs(($afterScroll.Top - $beforeScroll.Top) + 24 * $scrollScale) -le 1) 'A settings scroll step did not move controls by one line.'
            [void](Send $panel 0x0115 6 $scrollBar.ToInt64())
            [void][WinDockSettingsProbe]::GetWindowRect($scrollControl,[ref]$afterScroll)
            Assert ($afterScroll.Top -eq $beforeScroll.Top) 'Returning to the top did not restore settings control positions.'
            $bottomControl = [WinDockSettingsProbe]::GetDlgItem($panel,243)
            $sectionBefore = [WinDockSettingsProbe+Rect]::new()
            $sectionAfter = [WinDockSettingsProbe+Rect]::new()
            $viewportBounds = [WinDockSettingsProbe+Rect]::new()
            [void][WinDockSettingsProbe]::GetWindowRect($bottomControl,[ref]$sectionBefore)
            [void](Send $panel 0x0115 7 $scrollBar.ToInt64())
            [void][WinDockSettingsProbe]::GetWindowRect($bottomControl,[ref]$sectionAfter)
            [void][WinDockSettingsProbe]::GetWindowRect($viewport,[ref]$viewportBounds)
            $scrolledTitle = [WinDockSettingsProbe+Rect]::new()
            [void][WinDockSettingsProbe]::GetWindowRect([WinDockSettingsProbe]::GetDlgItem($panel,234),[ref]$scrolledTitle)
            Assert ($scrolledTitle.Bottom -eq $viewportBounds.Top) 'The status bar page title scrolled away with the content.'
            Assert ($sectionAfter.Top -lt $sectionBefore.Top -and $sectionAfter.Top -ge $viewportBounds.Top -and
                $sectionAfter.Bottom -le $viewportBounds.Bottom) "Scrolling to the bottom did not bring the page footer into the viewport. Before $($sectionBefore.Top)-$($sectionBefore.Bottom), after $($sectionAfter.Top)-$($sectionAfter.Bottom), viewport $($viewportBounds.Top)-$($viewportBounds.Bottom)."
            $scrollImage = Join-Path $outputFolder 'settings-scroll-bottom.bmp'
            [WinDockSettingsProbe]::Capture($panel,$scrollImage)
            [void](Send $panel 0x0115 6 $scrollBar.ToInt64())
            [void][WinDockSettingsProbe]::GetWindowRect($bottomControl,[ref]$sectionAfter)
            Assert ($sectionAfter.Top -eq $sectionBefore.Top) 'Returning to the top did not restore offscreen settings controls.'
        } elseif ($page -eq 4) {
            Assert (![WinDockSettingsProbe]::IsWindowVisible($scrollBar) -and ![WinDockSettingsProbe]::IsWindowVisible($viewport)) 'A short settings page showed its hidden scrollbar or viewport.'
        }
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,241)) -eq ($page -eq 1)) 'Reset appearance must only appear in Appearance.'
        $visible = @(210,211,396,215,233,264,270)[$page]
        Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel, $visible))) "Page $page control is not visible."
        if ($page -eq 1) { Assert-CombinedAppearance $panel }
        if ($page -eq 5) {
            Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,280))) 'The tray icon toggle is missing.'
            Assert ((Send ([WinDockSettingsProbe]::GetDlgItem($panel,280)) 0x00f0).ToInt64() -eq $saved.ShowTrayIcon) 'The tray icon toggle does not reflect its saved preference.'
            $startupControl = [WinDockSettingsProbe]::GetDlgItem($panel,386)
            Assert ([WinDockSettingsProbe]::IsWindowVisible($startupControl)) 'The startup toggle is missing.'
            Assert ((Send $startupControl 0x00f0).ToInt64() -eq [int]$savedStartupEnabled) 'The startup toggle does not reflect the current Run entry.'
            Assert ([WinDockSettingsProbe]::IsWindowVisible([WinDockSettingsProbe]::GetDlgItem($panel,300))) 'The monitor follow toggle is missing.'
            Assert ((Send ([WinDockSettingsProbe]::GetDlgItem($panel,300)) 0x00f0).ToInt64() -eq $saved.FollowMouseMonitor) 'The monitor follow toggle does not reflect its saved preference.'
            foreach ($id in 260..262) {
                Assert ([WinDockSettingsProbe]::GetDlgItem($panel, $id) -eq [IntPtr]::Zero) "Removed folder control $id is still present."
            }
        }
        Start-Sleep -Milliseconds 100
        $bmp = Join-Path $outputFolder "settings-page-$page.bmp"
        [WinDockSettingsProbe]::Capture($panel, $bmp)
        Add-Type -AssemblyName System.Drawing
        $image = [Drawing.Bitmap]::new($bmp)
        try { $image.Save((Join-Path $outputFolder "settings-page-$page.png"), [Drawing.Imaging.ImageFormat]::Png) }
        finally { $image.Dispose() }
    }
    Click $panel 202
    $statusBar = [WinDockSettingsProbe]::Find($process.Id, 'WinDock.StatusBar')
    Assert ($statusBar -ne [IntPtr]::Zero) 'The top status bar is missing.'
    foreach ($mode in 0..2) {
        Click $panel (389 + $mode)
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','StatusBarMaterial',-1,$config) -eq $mode) "Status bar material $mode was not saved."
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Material',$saved.Material,$config) -eq $saved.Material) 'Status bar material changed Dock material.'
        Assert ([WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,396)) -eq ($mode -ne 0)) 'The status opacity slider does not follow the material.'
    }
    Track $panel 396 35 5
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','StatusBarOpacity',74,$config) -eq 74) 'Status bar opacity was saved before release.'
    Track $panel 396 35 8
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','StatusBarOpacity',-1,$config) -eq 35) 'Status bar opacity was not saved on release.'
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Opacity',$saved.Opacity,$config) -eq $saved.Opacity) 'Status bar opacity changed Dock opacity.'
    $statusColor = [WinDockSettingsProbe]::GetDlgItem($panel,393)
    Assert ((Send $statusColor 0x0146).ToInt32() -eq 5) 'The status bar should expose only its five built-in color themes.'
    Assert ([WinDockSettingsProbe]::GetDlgItem($panel,394) -eq [IntPtr]::Zero) 'The status bar should not expose a custom color picker.'
    [void](Send $statusColor 0x014e 2)
    [void](Send $panel 0x0111 (393 -bor (1 -shl 16)) $statusColor.ToInt64())
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','StatusBarBackgroundColor',0,$config) -eq $presets[2]) 'Status bar theme color was not saved.'
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BackgroundColor',$saved.BackgroundColor,$config) -eq $saved.BackgroundColor) 'Status bar theme color changed Dock color.'
    foreach ($enabled in @($false,$true)) {
        Set-Check $panel 398 $enabled
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','StatusBarTrayIcons',-1,$config) -eq [int]$enabled) 'Status bar tray visibility was not saved.'
    }
    Set-Check $panel 387 $false
    Assert (![WinDockSettingsProbe]::IsWindowVisible($statusBar)) 'Disabling the status bar left its window visible.'
    foreach ($id in @(389,390,391,393,396,398,403,404,405)) {
        Assert (![WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,$id))) "Disabled status bar control $id is still active."
    }
    Set-Check $panel 387 $true
    $statusBar = [WinDockSettingsProbe]::Find($process.Id, 'WinDock.StatusBar')
    Assert ([WinDockSettingsProbe]::IsWindowVisible($statusBar)) 'Re-enabling the status bar did not restore its window.'
    Track $panel 396 74
    Click $panel 390
    Click $panel 201
    foreach ($mode in 0..2) {
        Click $panel (252 + $mode)
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Material',-1,$config) -eq $mode) "Material $mode was not saved."
        $hasBackdrop = [WinDockSettingsProbe]::GetProp($panel,'WinDock.GlassBackdrop') -ne [IntPtr]::Zero
        Assert (!$hasBackdrop) "Dock material $mode enabled a settings backdrop."
        Assert-SolidPanel $panel $mode
        [void](Read-DockMenu)
        foreach ($key in @('Opacity','BorderOpacity','BackgroundColor','CornerRadius','IconSize')) {
            Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock',$key,$saved[$key],$config) -eq $saved[$key]) "Changing Dock material changed $key."
        }
    }
    Click $panel (252 + $saved.Material)
    Click $panel 205
    foreach ($enabled in @($false, $true)) {
        Set-Check $panel 265 $enabled
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','AvoidFullscreen',-1,$config) -eq [int]$enabled) 'Fullscreen preference did not save.'
    }
    Set-Check $panel 265 ([bool]$saved.AvoidFullscreen)
    $monitorCombo = [WinDockSettingsProbe]::GetDlgItem($panel,264)
    foreach ($index in @(1,0)) {
        if ((Send $monitorCombo 0x0146).ToInt64() -gt $index) {
            [void](Send $monitorCombo 0x014e $index)
            [void](Send $panel 0x0111 (264 -bor (1 -shl 16)) $monitorCombo.ToInt64())
            $device = [WinDockSettingsProbe]::ReadIni($config,'Dock','Monitor')
            Assert (($index -eq 0 -and $device -eq '') -or ($index -gt 0 -and $device -ne '')) 'Monitor preference was not saved.'
        }
    }
    $samples.Add((Memory 'navigation_exercised'))
    Click $panel 201
    Click $panel 216
    $windowTitle.Clear() | Out-Null
    [void][WinDockSettingsProbe]::GetWindowText($panel, $windowTitle, $windowTitle.Capacity)
    $pageTitle = [Text.StringBuilder]::new(128)
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,234), $pageTitle, $pageTitle.Capacity)
    $languageLabel = [Text.StringBuilder]::new(128)
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,216), $languageLabel, $languageLabel.Capacity)
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Language',-1,$config) -eq 1) 'Chinese language was not saved.'
    Assert ($windowTitle.ToString() -eq 'Nuvio 设置') 'Chinese did not update the settings window title.'
    Assert ($pageTitle.ToString() -eq '外观') 'Chinese did not update the current page.'
    Assert ($languageLabel.ToString() -eq '中文') 'The language selector label did not follow the selected language.'
    $zhPageTitles = @('Dock','外观','顶部状态栏','语言','帮助与关于','行为','固定应用','快捷搜索','剪贴板')
    foreach ($page in @(0,1,2,6,7,8,5,4)) {
        if ($page -eq 6) { Click $panel 200; Click $panel 255 } else { Click $panel (200 + $page) }
        Assert-PanelLayout $panel "Chinese page $page"
        Assert-ShortcutControls $panel $page 'zh'
        if ($page -eq 0) {
            foreach ($entry in @(@(375,'星期格式'), @(376,'周一'), @(377,'星期一'))) {
                $weekdayLabel = [Text.StringBuilder]::new(128)
                [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,$entry[0]),$weekdayLabel,$weekdayLabel.Capacity)
                Assert ($weekdayLabel.ToString() -eq $entry[1]) "Chinese clock control $($entry[0]) has the wrong label."
            }
        }
        if ($page -eq 1) { Assert-BorderControl $panel 'zh'; Assert-CombinedAppearance $panel }
        if ($page -eq 6) { Assert-ListIcons $panel 'pinned-zh' }
        $pageTitle.Clear() | Out-Null
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,234), $pageTitle, $pageTitle.Capacity)
        Assert ($pageTitle.ToString() -eq $zhPageTitles[$page]) "Chinese page $page did not update its title."
        $bmp = Join-Path $outputFolder "settings-page-zh-$page.bmp"
        [WinDockSettingsProbe]::Capture($panel, $bmp)
        $image = [Drawing.Bitmap]::new($bmp)
        try { $image.Save((Join-Path $outputFolder "settings-page-zh-$page.png"), [Drawing.Imaging.ImageFormat]::Png) }
        finally { $image.Dispose() }
    }
    Test-HelpPage $panel 'zh'
    $panel = Test-InstalledAppScan $panel 'zh'
    $chineseMenu = Read-DockMenu
    foreach ($label in @('管理固定应用...','自动隐藏 Dock','设置...','任务管理器','退出 Nuvio')) {
        Assert ($chineseMenu -contains $label) "Chinese Dock menu is missing '$label'."
    }
    Click $panel 201
    Click $panel 215
    $windowTitle.Clear() | Out-Null
    [void][WinDockSettingsProbe]::GetWindowText($panel, $windowTitle, $windowTitle.Capacity)
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Language',-1,$config) -eq 0) 'English language was not saved.'
    Assert ($windowTitle.ToString() -eq 'Nuvio Settings') 'English did not update the settings window title.'
    $pageTitle.Clear() | Out-Null
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,234), $pageTitle, $pageTitle.Capacity)
    Assert ($pageTitle.ToString() -eq 'Appearance') 'English did not update the current page.'
    foreach ($page in @(0,1,2,6,7,8,5,4)) {
        if ($page -eq 6) { Click $panel 200; Click $panel 255 } else { Click $panel (200 + $page) }
        Assert-PanelLayout $panel "English page $page"
        Assert-ShortcutControls $panel $page 'en'
        if ($page -eq 1) { Assert-BorderControl $panel 'en'; Assert-CombinedAppearance $panel }
        if ($page -eq 6) { Assert-ListIcons $panel 'pinned-en' }
        $bmp = Join-Path $outputFolder "settings-page-en-$page.bmp"
        [WinDockSettingsProbe]::Capture($panel, $bmp)
        $image = [Drawing.Bitmap]::new($bmp)
        try { $image.Save((Join-Path $outputFolder "settings-page-en-$page.png"), [Drawing.Imaging.ImageFormat]::Png) }
        finally { $image.Dispose() }
    }
    Test-HelpPage $panel 'en'
    $panel = Test-InstalledAppScan $panel 'en'
    Click $panel 200
    Click $panel 256
    $systemItemKeys = @('ShowSettingsItem', 'ShowDesktopItem')
    $systemItemControls = @(248,250)
    foreach ($id in $systemItemControls) { Set-Check $panel $id $true }
    $allTargets = @(Read-PinTargets)
    $systemTargets = @($allTargets[0..1])
    $ordinaryTargets = @($allTargets | Where-Object { $_ -notin $systemTargets })
    foreach ($mask in 0..3) {
        foreach ($index in 0..1) {
            $enabled = ($mask -band (1 -shl $index)) -ne 0
            Set-Check $panel $systemItemControls[$index] $enabled
            Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock',$systemItemKeys[$index],-1,$config) -eq [int]$enabled) "System preference $index did not save for combination $mask."
        }
        $targets = @(Read-PinTargets)
        $expectedSystemTargets = @()
        foreach ($index in 0..1) {
            Assert (($targets -contains $systemTargets[$index]) -eq (($mask -band (1 -shl $index)) -ne 0)) "System pin $index is incorrect for combination $mask."
            if (($mask -band (1 -shl $index)) -ne 0) { $expectedSystemTargets += $systemTargets[$index] }
        }
        for ($index = 0; $index -lt $expectedSystemTargets.Count; $index++) {
            Assert ($targets[$index] -eq $expectedSystemTargets[$index]) "System pins are not leftmost in combination $mask."
        }
        Assert ((Compare-Object $ordinaryTargets @($targets | Where-Object { $_ -notin $systemTargets })).Count -eq 0) "Ordinary pins changed in combination $mask."
        Assert ($targets[-1] -eq '::{645FF040-5081-101B-9F08-00AA002F954E}') "Recycle Bin moved from the end in combination $mask."
    }
    foreach ($id in $systemItemControls) { Set-Check $panel $id $savedSystemItems[$id] }
    Click $panel 257
    $taskbarLabel.Clear() | Out-Null
    [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,245), $taskbarLabel, $taskbarLabel.Capacity)
    Assert ($taskbarLabel.ToString() -eq 'Automatically hide Windows taskbar') 'Taskbar label did not switch to English.'
    $englishMenu = Read-DockMenu
    foreach ($label in @('Manage pinned apps...','Automatically hide Dock','Settings...','Task Manager','Quit Nuvio')) {
        Assert ($englishMenu -contains $label) "English Dock menu is missing '$label'."
    }
    Click $panel 201
    Click $panel $(if ($saved.Language -eq 1) { 216 } else { 215 })
    Click $panel 205
    foreach ($enabled in @($true,$false)) {
        Set-Check $panel 280 $enabled
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','ShowTrayIcon',-1,$config) -eq [int]$enabled) "Tray icon preference $enabled was not saved."
    }
    Set-Check $panel 280 ([bool]$saved.ShowTrayIcon)
    $startupKey = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($startupRunPath)
    try {
        Set-Check $panel 386 $false
        Set-Check $panel 386 $true
        Assert ($startupKey.GetValue('Nuvio') -eq ('"{0}"' -f $exe)) 'The startup entry must point to the quoted executable path.'
        Assert ($startupKey.GetValueKind('Nuvio') -eq 'String') 'The startup entry must use REG_SZ.'
        Set-Check $panel 386 $false
        Assert ($startupKey.GetValueNames() -notcontains 'Nuvio') 'Disabling startup did not remove the Run entry.'
    } finally {
        try {
            if ($null -ne $savedStartupKind) { $startupKey.SetValue('Nuvio', $savedStartupValue, $savedStartupKind) }
            else { $startupKey.DeleteValue('Nuvio', $false) }
        } finally { $startupKey.Dispose() }
    }
    foreach ($enabled in @($false,$true)) {
        Set-Check $panel 300 $enabled
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','FollowMouseMonitor',-1,$config) -eq [int]$enabled) "Monitor follow preference $enabled was not saved."
    }
    Set-Check $panel 300 ([bool]$saved.FollowMouseMonitor)
    Click $panel 200
    Set-Check $panel 371 $true
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','ShowDockClock',-1,$config) -eq 1) 'Enabling the Dock clock did not save.'
    Click $panel 373
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockOnLeft',-1,$config) -eq 1) 'Left clock position did not save.'
    Click $panel 374
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockOnLeft',-1,$config) -eq 0) 'Right clock position did not save.'
    Click $panel 377
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockFullWeekday',-1,$config) -eq 1) 'Full weekday format did not save.'
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','ShowDockClock',-1,$config) -eq 1 -and
        [WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockOnLeft',-1,$config) -eq 0) 'Changing the weekday format also changed another clock preference.'
    Set-Check $panel 371 $false
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','ShowDockClock',-1,$config) -eq 0) 'Disabling the Dock clock did not save.'
    Click $panel 373
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockOnLeft',-1,$config) -eq 1) 'Clock position did not save while disabled.'
    Click $panel 376
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockFullWeekday',-1,$config) -eq 0) 'Short weekday format did not save while the clock was disabled.'
    Set-Check $panel 371 ([bool]$saved.ShowDockClock)
    Click $panel $(if ($saved.DockClockOnLeft) { 373 } else { 374 })
    Click $panel $(if ($saved.DockClockFullWeekday) { 377 } else { 376 })
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','ShowDockClock',-1,$config) -eq $saved.ShowDockClock) 'Dock clock preference did not return to its original value.'
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','DockClockOnLeft',-1,$config) -eq $saved.DockClockOnLeft) 'Clock position did not return to its original value.'
    Track $panel 210 60 5
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','IconSize',54,$config) -eq $saved.IconSize) 'Dragging wrote settings before release.'
    Track $panel 210 60
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','IconSize',0,$config) -eq 60) 'Icon size was not saved on release.'
    foreach ($value in @(36,72,48)) {
        Track $panel 210 $value 5
        Track $panel 210 $value
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','IconSize',0,$config) -eq $value) "Size $value was not saved."
    }
    Click $panel 213
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','AutoHide',0,$config) -ne $saved.AutoHide) 'Auto-hide checkbox did not save.'
    Click $panel 213
    $taskbarCheck = [WinDockSettingsProbe]::GetDlgItem($panel,245)
    if ((Send $taskbarCheck 0x00f0).ToInt64() -ne 0) { Click $panel 245 }
    $taskbarBaseline = [WinDockSettingsProbe]::TaskbarState() -band 3
    Click $panel 245
    $enabled = Wait-TaskbarFlags ($taskbarBaseline -bor 1)
    Assert $enabled 'Windows taskbar auto-hide was not enabled.'
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','HideWindowsTaskbar',0,$config) -eq 1) 'Taskbar auto-hide preference was not saved.'
    foreach ($mode in @(0,1)) {
        $button = 419 + $mode
        Assert ([WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,$button))) "Bottom edge mode $mode is disabled."
        Click $panel $button
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','TaskbarDockOnly',-1,$config) -eq $mode) "Bottom edge mode $mode was not saved."
        $hint = [Text.StringBuilder]::new(128)
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,246),$hint,$hint.Capacity)
        $expected = if ($mode) { 'entire edge|任意位置' } else { 'center|中央' }
        Assert ($hint.ToString() -match $expected) "Bottom edge hint did not reflect mode $mode."
    }
    Click $panel 245
    Assert (Wait-TaskbarFlags $taskbarBaseline) 'Windows taskbar state was not restored after disabling the option.'
    foreach ($id in @(419,420)) {
        Assert (![WinDockSettingsProbe]::IsWindowEnabled([WinDockSettingsProbe]::GetDlgItem($panel,$id))) "Bottom edge button $id remained enabled."
    }
    Click $panel 245
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','TaskbarDockOnly',-1,$config) -eq 1) 'Toggling taskbar auto-hide lost the edge preference.'
    Click $panel (419 + $saved.TaskbarDockOnly)
    if (!$saved.HideWindowsTaskbar) { Click $panel 245 }
    Assert (Wait-TaskbarFlags $originalTaskbarFlags) 'Taskbar flags did not return to their initial value.'
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','HideWindowsTaskbar',0,$config) -eq $saved.HideWindowsTaskbar) 'Taskbar preference did not return to its original value.'
    Assert (([WinDockSettingsProbe]::TaskbarState() -band 3) -eq $originalTaskbarFlags) 'Taskbar state differs from the value before this test.'
    Click $panel 201
    foreach ($value in @(20,100,65)) {
        Track $panel 211 $value 5
        Track $panel 211 $value
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Opacity',0,$config) -eq $value) "Opacity $value was not saved."
    }
    $lastBorder = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BorderOpacity',76,$config)
    foreach ($value in @(0,100,40,76)) {
        Track $panel 290 $value 5
        $label = [Text.StringBuilder]::new(128)
        [void][WinDockSettingsProbe]::GetWindowText([WinDockSettingsProbe]::GetDlgItem($panel,292),$label,$label.Capacity)
        Assert ($label.ToString() -eq "$value%") 'The border opacity preview value did not update.'
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BorderOpacity',76,$config) -eq $lastBorder) 'Dragging the border slider saved before release.'
        Track $panel 290 $value 8
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BorderOpacity',-1,$config) -eq $value) "Border opacity $value did not save on release."
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Opacity',0,$config) -eq 65) 'Border opacity changed shelf opacity.'
        $lastBorder = $value
    }
    Click $panel 200; Click $panel 201
    Assert ((Send ([WinDockSettingsProbe]::GetDlgItem($panel,290)) 0x0400).ToInt64() -eq 76) 'Border opacity was lost when changing pages.'
    foreach ($value in @(0,36,12)) {
        Track $panel 212 $value 5
        Track $panel 212 $value
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','CornerRadius',-1,$config) -eq $value) "Radius $value was not saved."
    }
    if ($originalPreset -ge 0) {
        $languageBeforeReset = [WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Language',-1,$config)
        Click $panel 241
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','IconSize',0,$config) -eq 54) 'Reset appearance did not reset size.'
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BorderOpacity',0,$config) -eq 76) 'Reset appearance did not restore the original border opacity.'
        Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','Language',-1,$config) -eq $languageBeforeReset) 'Reset appearance changed the interface language.'
    }
    Track $panel 210 $saved.IconSize
    Track $panel 211 $saved.Opacity
    Track $panel 290 $saved.BorderOpacity
    Track $panel 212 $saved.CornerRadius
    Click $panel 201
    if ($originalPreset -ge 0) {
        $combo = [WinDockSettingsProbe]::GetDlgItem($panel,214)
        foreach ($index in 0..4) {
            [void](Send $combo 0x014e $index)
            [void](Send $panel 0x0111 (214 -bor (1 -shl 16)) $combo.ToInt64())
            Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BackgroundColor',0,$config) -eq $presets[$index]) "Color preset $index did not save."
        }
        [void](Send $combo 0x014e $originalPreset)
        [void](Send $panel 0x0111 (214 -bor (1 -shl 16)) $combo.ToInt64())
    }
    $samples.Add((Memory 'before_color_dialog'))
    [void][WinDockSettingsProbe]::PostMessage([WinDockSettingsProbe]::GetDlgItem($panel,219),0x00f5,[IntPtr]::Zero,[IntPtr]::Zero)
    $dialog = [IntPtr]::Zero
    foreach ($attempt in 1..30) {
        Start-Sleep -Milliseconds 100
        $dialog = [WinDockSettingsProbe]::Find($process.Id,'#32770')
        if ($dialog -ne [IntPtr]::Zero) { break }
    }
    Assert ($dialog -ne [IntPtr]::Zero) 'Color dialog did not open.'
    $samples.Add((Memory 'color_dialog_open'))
    [void](Send $dialog 0x0111 2)
    Start-Sleep -Milliseconds 100
    Assert ([WinDockSettingsProbe]::GetPrivateProfileInt('Dock','BackgroundColor',0,$config) -eq $saved.BackgroundColor) 'Canceling color dialog changed the color.'
    $samples.Add((Memory 'controls_exercised'))
    Click $panel 2
    Wait-DockTestState { [WinDockSettingsProbe]::Find($process.Id, 'WinDock.Settings') -eq [IntPtr]::Zero } 'The title bar button did not close settings.'
    $panel = [IntPtr]::Zero
    foreach ($batch in 1..3) {
        foreach ($iteration in 1..10) {
            $panel = Open-Panel
            Click $panel 200
            Assert ([WinDockSettingsProbe]::GetDlgItem($panel, 210) -ne [IntPtr]::Zero) "Batch $batch, reopen $iteration failed."
            [void](Send $panel 0x0010)
            $panel = [IntPtr]::Zero
        }
        Wait-DockTestState { [WinDockSettingsProbe]::Find($process.Id, 'WinDock.Settings') -eq [IntPtr]::Zero } 'Settings did not close after the reopen batch.'
        $readings = @(foreach ($sample in 1..10) {
            Start-Sleep -Milliseconds 50
            [pscustomobject]@{gdi=[WinDockSettingsProbe]::GetGuiResources($process.Handle,0);
                user=[WinDockSettingsProbe]::GetGuiResources($process.Handle,1)}
        })
        $after = [pscustomobject]@{gdi=($readings.gdi | Measure-Object -Minimum).Minimum;
            user=($readings.user | Measure-Object -Minimum).Minimum;readings=$readings}
        $reopenResources.Add($after)
        $samples.Add((Memory "after_reopen_batch_$batch"))
        if ($batch -eq 1) { $warm = $after }
        else {
            Assert ($after.gdi -le $warm.gdi) "Steady GDI objects grew across panel open/close cycles: $($warm.gdi) -> $($after.gdi)."
            Assert ($after.user -le $warm.user) "Steady USER objects grew across panel open/close cycles: $($warm.user) -> $($after.user)."
        }
    }
    $result = [ordered]@{ passed = $true; checks = $checks; dpi = $dpi; samples = $samples; reopen_resources = $reopenResources }
    $result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Report -Encoding utf8
    [pscustomobject]@{
        Passed = $true; Checks = $checks; Dpi = $dpi
        TotalWorkingSetPeakMiB = [Math]::Round(($samples | Measure-Object working_set -Maximum).Maximum / 1MB, 2)
        PrivateWorkingSetPeakMiB = [Math]::Round(($samples | Measure-Object private_working_set -Maximum).Maximum / 1MB, 2)
        GdiObjectsBeforeAfterReopens = "$($warm.gdi) / $($after.gdi)"
        UserObjectsBeforeAfterReopens = "$($warm.user) / $($after.user)"
        Report = $Report
    } | Format-List
} catch {
    [ordered]@{passed=$false;checks=$checks;error=$_.Exception.Message;stack=$_.ScriptStackTrace;samples=$samples;reopen_resources=$reopenResources} |
        ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Report -Encoding utf8
    throw
} finally {
    try {
        if ($panel -eq [IntPtr]::Zero) { $panel = Open-Panel }
        Click $panel 200
        Track $panel 210 $saved.IconSize
        Click $panel 256
        foreach ($id in $savedSystemItems.Keys) { Set-Check $panel $id $savedSystemItems[$id] }
        Click $panel 257
        Set-Check $panel 371 ([bool]$saved.ShowDockClock)
        Click $panel $(if ($saved.DockClockOnLeft) { 373 } else { 374 })
        Click $panel $(if ($saved.DockClockFullWeekday) { 377 } else { 376 })
        foreach ($entry in @(@(213, $saved.AutoHide), @(245, $saved.HideWindowsTaskbar))) {
            $check = [WinDockSettingsProbe]::GetDlgItem($panel, $entry[0])
            if ((Send $check 0x00f0).ToInt64() -ne $entry[1]) {
                [void](Send $check 0x00f1 $entry[1])
                [void](Send $panel 0x0111 $entry[0] $check.ToInt64())
            }
        }
        Click $panel 205
        Set-Check $panel 280 ([bool]$saved.ShowTrayIcon)
        Set-Check $panel 300 ([bool]$saved.FollowMouseMonitor)
        Click $panel 201
        Click $panel (252 + $saved.Material)
        Track $panel 211 $saved.Opacity
        Track $panel 290 $saved.BorderOpacity
        Track $panel 212 $saved.CornerRadius
        Click $panel 201
        if ($originalPreset -ge 0) {
            $combo = [WinDockSettingsProbe]::GetDlgItem($panel,214)
            [void](Send $combo 0x014e $originalPreset)
            [void](Send $panel 0x0111 (214 -bor (1 -shl 16)) $combo.ToInt64())
        }
        Click $panel 201
        Click $panel $(if ($saved.Language -eq 1) { 216 } else { 215 })
        [void](Send $panel 0x0010)
    } catch { Write-Warning "Could not restore test controls through the panel: $($_.Exception.Message)" }
    if (!$LeaveOpen -and !$process.HasExited) {
        if ($main -ne [IntPtr]::Zero) { [void][WinDockSettingsProbe]::PostMessage($main, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) }
        else { [void]$process.CloseMainWindow() }
        if (!$process.WaitForExit(5000)) { throw "WinDock did not close; taskbar recovery data remains in $config" }
    }
    if ($LeaveOpen -and !$process.HasExited) { $panel = Open-Panel; Click $panel 201 }
    $process.Dispose()
}
