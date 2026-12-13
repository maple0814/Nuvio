param([string]$Report = '', [ValidateSet('release','debug','portable')][string]$Preset = 'release',
    [switch]$CurrentApplicationOnly, [switch]$VerifyShowDesktop, [switch]$SkipCurrentApplication)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\status-tray\tray.json' }
$profile = New-DockTestProfile $exe $Report
$config = Join-Path $profile 'prototype.ini'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type -ReferencedAssemblies System.Windows.Forms, System.Drawing @'
using System;
using System.Text;
using System.Threading;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Drawing;
public sealed class StatusTrayFixture : NativeWindow, IDisposable {
    public readonly Guid IconGuid;
    public const string Label = "Nuvio status tray regression fixture";
    readonly ManualResetEvent ready = new ManualResetEvent(false);
    readonly Thread thread;
    int activations, contextMenus, menuMode = 1, commands;
    public bool Version4 = true;
    IntPtr customMenu;
    TrayPopup popup;
    public int Activations { get { return Volatile.Read(ref activations); } }
    public int ContextMenus { get { return Volatile.Read(ref contextMenus); } }
    public int MenuMode { get { return Volatile.Read(ref menuMode); } set { Volatile.Write(ref menuMode, value); } }
    public int Commands { get { return Volatile.Read(ref commands); } }
    public IntPtr CustomMenu { get { return Interlocked.CompareExchange(ref customMenu, IntPtr.Zero, IntPtr.Zero); } }
    void SetCustomMenu(IntPtr window) { Interlocked.Exchange(ref customMenu, window); }
    void CompleteCustomMenu() { Interlocked.Increment(ref commands); SetCustomMenu(IntPtr.Zero); }
    public StatusTrayFixture() : this(Guid.NewGuid()) { }
    public StatusTrayFixture(Guid guid) {
        IconGuid = guid;
        thread = new Thread(() => {
            SetThreadDpiAwarenessContext((IntPtr)(-4));
            CreateHandle(new CreateParams { Caption = Label });
            Register(); ready.Set(); Application.Run();
        });
        thread.IsBackground = true; thread.SetApartmentState(ApartmentState.STA); thread.Start();
        if (!ready.WaitOne(5000)) throw new Exception("Tray fixture did not start");
    }
    void Register() {
        var data = new Notification { Size = (uint)Marshal.SizeOf(typeof(Notification)), Window = Handle,
            Id = 72, Flags = 0xa7, Callback = 0x8001, Icon = SystemIcons.Information.Handle, Tip = Label, Guid = IconGuid };
        Shell_NotifyIcon(0, ref data); data.Version = Version4 ? 4u : 0u; Shell_NotifyIcon(4, ref data);
    }
    public bool Modify(bool warning) {
        var data = new Notification { Size = (uint)Marshal.SizeOf(typeof(Notification)), Window = Handle,
            Id = 72, Flags = 0xa6, Icon = (warning ? SystemIcons.Warning : SystemIcons.Information).Handle,
            Tip = warning ? "Nuvio live warning" : Label, Guid = IconGuid };
        return Shell_NotifyIcon(1, ref data);
    }
    void Remove() {
        var data = new Notification { Size = (uint)Marshal.SizeOf(typeof(Notification)), Window = Handle, Id = 72, Flags = 0x20, Guid = IconGuid };
        Shell_NotifyIcon(2, ref data);
    }
    void ShowMenu() {
        // Deliberately anchor to Explorer's original icon, as affected tray
        // applications do. The top bar must relocate the resulting popup.
        var identifier = new Identifier { Size = (uint)Marshal.SizeOf(typeof(Identifier)), Window = Handle, Id = 72, Guid = IconGuid };
        Rect bounds;
        if (Shell_NotifyIconGetRect(ref identifier, out bounds) < 0) return;
        SetForegroundWindow(Handle);
        if (MenuMode >= 3 && popup != null && popup.Handle != IntPtr.Zero) {
            if (MenuMode == 4) {
                ShowWindow(popup.Handle, 4);
                Thread.Sleep(40);
            }
            popup.Remove(); popup = null;
        } else if (MenuMode >= 2) {
            popup = new TrayPopup(this, bounds);
        } else {
            IntPtr menu = CreatePopupMenu(), submenu = CreatePopupMenu();
            try {
                AppendMenu(menu, 0, (UIntPtr)1, "Regression command");
                AppendMenu(submenu, 0, (UIntPtr)2, "Nested command");
                AppendMenu(menu, 0x10, (UIntPtr)submenu.ToInt64(), "More");
                uint command = TrackPopupMenuEx(menu, 0x108, bounds.Right, bounds.Top, Handle, IntPtr.Zero);
                if (command != 0) Interlocked.Increment(ref commands);
            } finally { DestroyMenu(menu); }
        }
        PostMessage(Handle, 0, IntPtr.Zero, IntPtr.Zero);
    }
    sealed class TrayPopup : NativeWindow {
        readonly StatusTrayFixture fixture;
        public TrayPopup(StatusTrayFixture fixture, Rect bounds) {
            this.fixture = fixture;
            CreateHandle(new CreateParams { Caption = "Nuvio custom tray menu", Parent = fixture.Handle,
                Style = unchecked((int)0x80000000), ExStyle = 0x88, X = bounds.Right - 240, Y = bounds.Top - 100,
                Width = 240, Height = 100 });
            fixture.SetCustomMenu(Handle);
            ShowWindow(Handle, 4);
        }
        public void Remove() { fixture.SetCustomMenu(IntPtr.Zero); DestroyHandle(); }
        protected override void WndProc(ref Message message) {
            if (message.Msg == 0x202) {
                fixture.CompleteCustomMenu();
                if (fixture.MenuMode >= 3) ShowWindow(Handle, 0);
                else DestroyHandle();
                return;
            }
            base.WndProc(ref message);
        }
    }
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr window, int command);
    protected override void WndProc(ref Message message) {
        if (message.Msg == 0x8001) {
            int action = (int)(message.LParam.ToInt64() & 0xffff);
            if (action == 0x400 || action == 0x202) Interlocked.Increment(ref activations);
            if (action == (Version4 ? 0x7b : 0x205)) { Interlocked.Increment(ref contextMenus); ShowMenu(); }
        }
        if (message.Msg == 0x8002) { Remove(); Register(); return; }
        if (message.Msg == 0x10) { Remove(); DestroyHandle(); Application.ExitThread(); return; }
        base.WndProc(ref message);
    }
    public void Reregister() { SendMessage(Handle, 0x8002, IntPtr.Zero, IntPtr.Zero); }
    public void Dispose() {
        PostMessage(Handle, 0x10, IntPtr.Zero, IntPtr.Zero);
        if (!thread.Join(5000)) throw new Exception("Tray fixture did not stop");
        ready.Dispose();
    }
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] struct Notification {
        public uint Size; public IntPtr Window; public uint Id, Flags, Callback; public IntPtr Icon;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=128)] public string Tip;
        public uint State, StateMask;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=256)] public string Info;
        public uint Version;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=64)] public string Title;
        public uint InfoFlags; public Guid Guid; public IntPtr Balloon;
    }
    [StructLayout(LayoutKind.Sequential)] struct Identifier { public uint Size; public IntPtr Window; public uint Id; public Guid Guid; }
    [DllImport("shell32.dll")] static extern int Shell_NotifyIconGetRect(ref Identifier identifier, out Rect bounds);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] static extern IntPtr CreatePopupMenu();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool AppendMenu(IntPtr menu, uint flags, UIntPtr id, string text);
    [DllImport("user32.dll")] static extern uint TrackPopupMenuEx(IntPtr menu, uint flags, int x, int y, IntPtr owner, IntPtr parameters);
    [DllImport("user32.dll")] static extern bool DestroyMenu(IntPtr menu);
    [StructLayout(LayoutKind.Sequential)] struct MenuInfo {
        public uint Size; public Rect Bounds; public IntPtr Menu, Owner; public uint Flags;
    }
    [DllImport("user32.dll")] static extern bool GetMenuBarInfo(IntPtr window, int objectId, int itemId, ref MenuInfo info);
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr window, IntPtr menu, uint item, out Rect bounds);
    public static Rect ItemBounds(IntPtr window, uint item) {
        var info = new MenuInfo { Size = (uint)Marshal.SizeOf(typeof(MenuInfo)) };
        Rect bounds;
        if (!GetMenuBarInfo(window, -4, 0, ref info) || !GetMenuItemRect(window, info.Menu, item, out bounds))
            throw new Exception("Could not query popup menu item");
        return bounds;
    }
    public static void SelectMenuItem(IntPtr window, uint item, bool openSubmenu) {
        Rect bounds = ItemBounds(window, item);
        if (!SetCursorPos((bounds.Left + bounds.Right) / 2, (bounds.Top + bounds.Bottom) / 2)) {
            // Both native fixture menus have unique initial letters, even without mouse input.
            uint process;
            GetWindowThreadProcessId(window, out process);
            string label = MenuLabel(window, item);
            if (process != System.Diagnostics.Process.GetCurrentProcess().Id ||
                (label != "Regression command" && label != "More" && label != "Nested command"))
                throw new Exception("Cannot move the pointer to the target menu item");
            PostMessage(window, 0x102, (IntPtr)label[0], IntPtr.Zero);
            return;
        }
        Thread.Sleep(100);
        if (openSubmenu) return;
        Point cursor;
        if (!GetCursorPos(out cursor) || WindowFromPoint(cursor) != window || cursor.X < bounds.Left ||
            cursor.X >= bounds.Right || cursor.Y < bounds.Top || cursor.Y >= bounds.Bottom)
            throw new Exception("Pointer left the target menu item");
        mouse_event(2, 0, 0, 0, UIntPtr.Zero);
        mouse_event(4, 0, 0, 0, UIntPtr.Zero);
    }
    public static void ClickAt(IntPtr window, int x, int y) {
        if (WindowFromPoint(new Point { X = x, Y = y }) != window) throw new Exception("Click target is covered");
        if (!SetCursorPos(x, y)) {
            Rect rect;
            GetWindowRect(window, out rect);
            var point = (IntPtr)((x - rect.Left) | ((y - rect.Top) << 16));
            PostMessage(window, 0x201, (IntPtr)1, point);
            PostMessage(window, 0x202, IntPtr.Zero, point);
            return;
        }
        mouse_event(2, 0, 0, 0, UIntPtr.Zero);
        mouse_event(4, 0, 0, 0, UIntPtr.Zero);
    }
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr window);
    public static uint MenuState(IntPtr window, uint item) {
        var info = new MenuInfo { Size = (uint)Marshal.SizeOf(typeof(MenuInfo)) };
        if (!GetMenuBarInfo(window, -4, 0, ref info)) throw new Exception("Could not query popup menu");
        return GetMenuState(info.Menu, item, 0x400);
    }
    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetMenuString(IntPtr menu, uint item, StringBuilder text, int count, uint flags);
    public static string MenuLabel(IntPtr window, uint item) {
        var info = new MenuInfo { Size = (uint)Marshal.SizeOf(typeof(MenuInfo)) };
        if (!GetMenuBarInfo(window, -4, 0, ref info)) throw new Exception("Could not query popup menu");
        var text = new StringBuilder(1024);
        GetMenuString(info.Menu, item, text, text.Capacity, 0x400);
        return text.ToString();
    }
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] static extern void mouse_event(uint flags, uint x, uint y, uint data, UIntPtr extra);
    public delegate bool Enumerator(IntPtr window, IntPtr extra);
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)] static extern bool Shell_NotifyIcon(uint command, ref Notification data);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator callback, IntPtr extra);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr window, Enumerator callback, IntPtr extra);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder text, int count);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr window, StringBuilder text, int count);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr window);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr window, uint command);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out Rect bounds);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);
    public delegate bool MonitorEnumerator(IntPtr monitor, IntPtr dc, IntPtr rect, IntPtr extra);
    [StructLayout(LayoutKind.Sequential)] public struct MonitorInfo { public int Size; public Rect Bounds, Work; public uint Flags; }
    public sealed class Display { public IntPtr Handle; public MonitorInfo Info; }
    [DllImport("user32.dll")] static extern bool EnumDisplayMonitors(IntPtr dc, IntPtr clip, MonitorEnumerator callback, IntPtr extra);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string name);
    public static Display[] Displays() {
        var displays = new List<Display>();
        EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (monitor,dc,rect,extra) => {
            var info = new MonitorInfo { Size = Marshal.SizeOf(typeof(MonitorInfo)) };
            if (!GetMonitorInfo(monitor, ref info)) throw new Exception("Could not query monitor");
            displays.Add(new Display { Handle = monitor, Info = info }); return true;
        }, IntPtr.Zero);
        return displays.ToArray();
    }
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string className, string title);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section, string key, int fallback, string path);
    public static IntPtr Find(int process, string className, IntPtr owner) {
        var windows = All(process, className, owner);
        return windows.Length == 0 ? IntPtr.Zero : windows[0];
    }
    public static IntPtr[] All(int process, string className, IntPtr owner) {
        var result = new List<IntPtr>();
        EnumWindows((window, extra) => {
            uint id; GetWindowThreadProcessId(window, out id);
            var name = new StringBuilder(128); GetClassName(window, name, name.Capacity);
            if (id == process && name.ToString() == className && (owner == IntPtr.Zero || GetWindow(window, 4) == owner)) {
                result.Add(window);
            }
            return true;
        }, IntPtr.Zero);
        return result.ToArray();
    }
    [StructLayout(LayoutKind.Sequential)] struct ToolInfo {
        public uint Size, Flags; public IntPtr Window, Id; public Rect Bounds;
        public IntPtr Instance, Text, Param, Reserved;
    }
    public sealed class Tool { public long Id; public string Text; public Rect Bounds; }
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, int process);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll")] static extern IntPtr VirtualAllocEx(IntPtr process, IntPtr address, UIntPtr size, uint type, uint protection);
    [DllImport("kernel32.dll")] static extern bool VirtualFreeEx(IntPtr process, IntPtr address, UIntPtr size, uint type);
    [DllImport("kernel32.dll")] static extern bool WriteProcessMemory(IntPtr process, IntPtr address, byte[] data, UIntPtr size, out UIntPtr written);
    [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr process, IntPtr address, byte[] data, UIntPtr size, out UIntPtr read);
    public static Tool[] Tools(int processId, IntPtr tooltip) {
        var process = OpenProcess(0x38, false, processId);
        if (process == IntPtr.Zero) throw new Exception("Could not open tooltip owner");
        int size = Marshal.SizeOf(typeof(ToolInfo));
        var remote = VirtualAllocEx(process, IntPtr.Zero, (UIntPtr)(size + 4096), 0x3000, 4);
        var local = Marshal.AllocHGlobal(size);
        try {
            if (remote == IntPtr.Zero) throw new Exception("Could not allocate tooltip query");
            int count = SendMessage(tooltip, 0x40d, IntPtr.Zero, IntPtr.Zero).ToInt32();
            var result = new List<Tool>();
            for (int index = 0; index < count; ++index) {
                var data = new byte[size];
                Marshal.StructureToPtr(new ToolInfo { Size = (uint)size, Text = IntPtr.Add(remote, size) }, local, false);
                Marshal.Copy(local, data, 0, size);
                UIntPtr bytes;
                if (!WriteProcessMemory(process, remote, data, (UIntPtr)size, out bytes) ||
                    SendMessage(tooltip, 0x43a, (IntPtr)index, remote) == IntPtr.Zero ||
                    !ReadProcessMemory(process, remote, data, (UIntPtr)size, out bytes)) throw new Exception("Could not enumerate tooltip");
                Marshal.Copy(data, 0, local, size);
                var tool = (ToolInfo)Marshal.PtrToStructure(local, typeof(ToolInfo));
                var text = new StringBuilder();
                for (int offset = 0; offset < 1024; offset += 2) {
                    var character = new byte[2];
                    if (!ReadProcessMemory(process, IntPtr.Add(tool.Text, offset), character, (UIntPtr)2, out bytes)) throw new Exception("Could not read tooltip text at " + tool.Text.ToString("x"));
                    char value = (char)(character[0] | character[1] << 8);
                    if (value == '\0') break;
                    text.Append(value);
                }
                result.Add(new Tool { Id = tool.Id.ToInt64(), Text = text.ToString(), Bounds = tool.Bounds });
            }
            return result.ToArray();
        } finally {
            Marshal.FreeHGlobal(local);
            if (remote != IntPtr.Zero) VirtualFreeEx(process, remote, UIntPtr.Zero, 0x8000);
            CloseHandle(process);
        }
    }
    public static IntPtr Control(IntPtr panel, int id) {
        IntPtr result = IntPtr.Zero;
        EnumChildWindows(panel, (window, extra) => {
            if (GetDlgCtrlID(window) == id) { result = window; return false; }
            return true;
        }, IntPtr.Zero);
        return result;
    }
    public static IntPtr Row(IntPtr panel) {
        IntPtr result = IntPtr.Zero;
        EnumChildWindows(panel, (window, extra) => {
            if (GetDlgCtrlID(window) < 1000) return true;
            var name = new StringBuilder(256); GetWindowText(window, name, name.Capacity);
            if (name.ToString() == Label) { result = window; return false; }
            return true;
        }, IntPtr.Zero);
        return result;
    }
}
'@
function Send($window, [uint32]$message, [long]$wparam = 0, [long]$lparam = 0) {
    [StatusTrayFixture]::SendMessage($window, $message, [IntPtr]$wparam, [IntPtr]$lparam)
}
function Assert($condition, [string]$message) { if (!$condition) { throw $message }; $script:checks++ }
function Control([int]$id) { [StatusTrayFixture]::Control($script:panel, $id) }
function Click([int]$id) { [void](Send (Control $id) 0xf5) }
function Find([string]$class) { [StatusTrayFixture]::Find($process.Id, $class, [IntPtr]::Zero) }
function Refresh-Tray {
    # The production reader polls Explorer every three seconds.
    Start-Sleep -Milliseconds 3400
    Assert (!$process.HasExited) 'Nuvio exited while refreshing tray icons.'
}
function Row { [StatusTrayFixture]::Row($panel) }
function Bars { [StatusTrayFixture]::All($process.Id, 'WinDock.StatusBar', [IntPtr]::Zero) }
function Tools($status, [switch]$Application, [switch]$Actions) {
    $tooltip = [StatusTrayFixture]::Find($process.Id, 'tooltips_class32', $status)
    Assert ($tooltip -ne [IntPtr]::Zero) 'A status bar has no tooltip window.'
    # A layout update can replace the tooltip entries between GETTOOLCOUNT and ENUMTOOLS.
    for ($attempt = 0; $attempt -lt 4; $attempt++) {
        try {
            $entries = [StatusTrayFixture]::Tools($process.Id, $tooltip)
            break
        } catch {
            if ($attempt -eq 3 -or $_.Exception.GetBaseException().Message -ne 'Could not enumerate tooltip') { throw }
            Start-Sleep -Milliseconds 25
        }
    }
    $entries | Where-Object {
        if ($Application -and $Actions) { $_.Id -in 0x10000, 0x10001, 0x10002 }
        elseif ($Application) { $_.Id -eq 0x10000 }
        elseif ($Actions) { $_.Id -in 0x10001, 0x10002 }
        else { $_.Id -lt 0x10000 }
    }
}
function Assert-Bars {
    $bars = @(Bars)
    $displays = @([StatusTrayFixture]::Displays())
    Assert ($bars.Count -eq $displays.Count) 'Each display must have exactly one status bar.'
    $expected = $null; $monitors = @()
    foreach ($bar in $bars) {
        Assert ([StatusTrayFixture]::IsWindowVisible($bar)) 'A desktop status bar is hidden.'
        $monitor = [StatusTrayFixture]::MonitorFromWindow($bar, 2)
        Assert ($monitors -notcontains $monitor) 'Two status bars occupy the same display.'
        $monitors += $monitor
        $display = @($displays | Where-Object { $_.Handle -eq $monitor })[0]
        $bounds = [StatusTrayFixture+Rect]::new()
        [void][StatusTrayFixture]::GetWindowRect($bar, [ref]$bounds)
        Assert ($bounds.Left -eq $display.Info.Bounds.Left -and $bounds.Right -eq $display.Info.Bounds.Right -and
            $bounds.Top -eq $display.Info.Bounds.Top) 'A status bar does not span the top of its display.'
        $height = [int][Math]::Round(34 * [StatusTrayFixture]::GetDpiForWindow($bar) / 96.0, [MidpointRounding]::AwayFromZero)
        Assert ($bounds.Bottom - $bounds.Top -eq $height) "A status bar has the wrong DPI-scaled height, actual $($bounds.Bottom - $bounds.Top), expected $height."
        Assert ($display.Info.Work.Top -eq $bounds.Bottom) "The display work area top is $($display.Info.Work.Top), status bar bottom is $($bounds.Bottom)."
        $labels = @((Tools $bar) | ForEach-Object { $_.Text }) | ConvertTo-Json -Compress
        if ($null -eq $expected) { $expected = $labels }
        else { Assert ($labels -eq $expected) 'Displays have different tray icon contents or order.' }
    }
}
function Count-Icons {
    Assert-Bars
    $status = Find 'WinDock.StatusBar'
    @(Tools $status).Count
}
function Get-FixtureColor([string]$label) {
    $bar = Find 'WinDock.StatusBar'
    try {
        Wait-DockTestState {
            try { $script:liveTool = @((Tools $bar) | Where-Object { $_.Text -eq $label })[0] }
            catch { return $false } # A layout pass can replace the tools during enumeration.
            $null -ne $liveTool
        } "The live tray tooltip did not update to '$label'."
    } catch {
        $actual = @((Tools $bar) | Where-Object { $_.Text -match 'Nuvio (live|status tray)' }).Text
        throw "$($_.Exception.Message) Found '$actual'."
    }
    $tool = $liveTool
    $bounds = [StatusTrayFixture+Rect]::new()
    [void][StatusTrayFixture]::GetWindowRect($bar, [ref]$bounds)
    $width = $tool.Bounds.Right - $tool.Bounds.Left
    $height = $bounds.Bottom - $bounds.Top
    $image = [Drawing.Bitmap]::new($width, $height)
    $graphics = [Drawing.Graphics]::FromImage($image)
    try {
        $graphics.CopyFromScreen(($bounds.Left + $tool.Bounds.Left), $bounds.Top, 0, 0, $image.Size)
        $yellow = 0
        for ($y = 0; $y -lt $height; $y++) {
            for ($x = 0; $x -lt $width; $x++) {
                $color = $image.GetPixel($x, $y)
                if ($color.R -gt 180 -and $color.G -gt 120 -and $color.B -lt 110) { $yellow++ }
            }
        }
        return $yellow
    } finally { $graphics.Dispose(); $image.Dispose() }
}
function Start-Dock {
    $script:process = Start-DockTestProcess $exe $profile
    Wait-DockTestState { (Find 'WinDock.VisualPrototype') -ne [IntPtr]::Zero } 'Nuvio did not start.'
    $script:main = Find 'WinDock.VisualPrototype'
    Wait-DockTestState { [StatusTrayFixture]::IsWindowVisible($main) -and @(Bars).Count -eq $displayCount } 'Nuvio did not finish creating all status bars.'
    [void](Send $main 0x111 12)
    $script:panel = Find 'WinDock.Settings'
    Click 202
    Refresh-Tray
}
function Stop-Dock {
    [void][StatusTrayFixture]::PostMessage($main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Assert ($process.WaitForExit(5000) -and $process.ExitCode -eq 0) 'Nuvio did not close normally.'
}
function Focus-ApplicationFixture($window) {
    if ([StatusTrayFixture]::SetCursorPos($window.Left + 30, $window.Top + 80)) {
        [StatusTrayFixture]::ClickAt($window.Handle, $window.Left + 30, $window.Top + 80)
    } else {
        $window.Activate()
    }
    Wait-DockTestState {
        [Windows.Forms.Application]::DoEvents()
        [StatusTrayFixture]::GetForegroundWindow() -eq $window.Handle
    } 'The application fixture could not acquire focus.'
}
function Assert-ApplicationTip([string]$text) {
    foreach ($bar in @(Bars)) {
        Wait-DockTestState { (Tools $bar -Application).Text -eq $text } 'The status bar did not follow the current application or window title.'
        Assert $true 'The status bar shows the expected app label.'
    }
}
function Click-BarTool($bar, $tool) {
    $bounds = [StatusTrayFixture+Rect]::new()
    [void][StatusTrayFixture]::GetWindowRect($bar, [ref]$bounds)
    [StatusTrayFixture]::ClickAt($bar, $bounds.Left + [int](($tool.Bounds.Left + $tool.Bounds.Right) / 2),
        $bounds.Top + [int](($tool.Bounds.Top + $tool.Bounds.Bottom) / 2))
}
function Test-CurrentApplication {
    Assert ((Send (Control 404) 0xf0).ToInt32() -eq 1) 'The current application should default to visible.'
    Assert ((Send (Control 405) 0xf0).ToInt32() -eq 0) 'The window title should default to hidden.'
    $appName = [Diagnostics.Process]::GetCurrentProcess().MainModule.FileVersionInfo.FileDescription
    $work = [Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    $windows = @([Windows.Forms.Form]::new(), [Windows.Forms.Form]::new())
    try {
        for ($index = 0; $index -lt $windows.Count; $index++) {
            $window = $windows[$index]
            $window.StartPosition = 'Manual'
            $window.Bounds = [Drawing.Rectangle]::new($work.Left + 24 + 350 * $index, $work.Top + 60, 310, 200)
            $window.TopMost = $true
            $window.Text = "Status bar window $index"
            if ($index -eq 0) { $window.Show() }
        }
        Focus-ApplicationFixture $windows[0]
        Assert-ApplicationTip $appName
        $singleWidths = @{}
        foreach ($bar in @(Bars)) {
            $tool = Tools $bar -Application
            $singleWidths[$bar] = $tool.Bounds.Right - $tool.Bounds.Left
            Click-BarTool $bar $tool
            Start-Sleep -Milliseconds 250
            Assert (![StatusTrayFixture]::IsWindowVisible((Find '#32768'))) 'A single window opened a window picker.'
            Assert ([StatusTrayFixture]::GetForegroundWindow() -eq $windows[0].Handle) 'The single window lost focus.'
        }
        $windows[1].Show()
        foreach ($bar in @(Bars)) {
            Wait-DockTestState {
                $tool = Tools $bar -Application
                $tool.Bounds.Right - $tool.Bounds.Left -gt $singleWidths[$bar]
            } 'Opening a second window did not reserve room for the dropdown arrow.'
        }
        Focus-ApplicationFixture $windows[0]
        Click 405
        Focus-ApplicationFixture $windows[0]
        Assert-ApplicationTip "$appName`n$($windows[0].Text)"
        $windows[0].Text = 'Updated status bar title'
        Assert-ApplicationTip "$appName`n$($windows[0].Text)"
        $windows[1].WindowState = 'Minimized'
        foreach ($bar in @(Bars)) {
            Focus-ApplicationFixture $windows[0]
            Assert-ApplicationTip "$appName`n$($windows[0].Text)"
            $tool = Tools $bar -Application
            $bounds = [StatusTrayFixture+Rect]::new()
            [void][StatusTrayFixture]::GetWindowRect($bar, [ref]$bounds)
            $corner = [StatusTrayFixture+Point]::new()
            $corner.X = $bounds.Left + $tool.Bounds.Left + 2
            $corner.Y = $bounds.Top + 1
            Assert ([StatusTrayFixture]::WindowFromPoint($corner) -eq $bar) 'The transparent app button lost its hit area.'
            [StatusTrayFixture]::ClickAt($bar, $corner.X, $bounds.Top + [int](($bounds.Bottom - $bounds.Top) / 2))
            Wait-DockTestState { ($script:applicationMenu = Find '#32768') -and [StatusTrayFixture]::IsWindowVisible($applicationMenu) } 'The current app did not open its window menu.'
            try {
                # A native menu becomes visible before its opening animation reaches the anchor.
                Wait-DockTestState {
                    $position = [StatusTrayFixture+Rect]::new()
                    [StatusTrayFixture]::GetWindowRect($applicationMenu, [ref]$position) -and
                        $position.Bottom -gt $position.Top -and [Math]::Abs($position.Top - $bounds.Bottom) -le 2
                } 'The application menu did not settle at the bottom of the status bar.' 1500
                $popup = [StatusTrayFixture+Rect]::new()
                [void][StatusTrayFixture]::GetWindowRect($applicationMenu, [ref]$popup)
                Assert ([StatusTrayFixture]::MonitorFromWindow($applicationMenu, 2) -eq [StatusTrayFixture]::MonitorFromWindow($bar, 2)) 'The window menu appeared on the wrong display.'
                Assert ([Math]::Abs($popup.Top - $bounds.Bottom) -le 2) 'The window menu appeared away from its status bar.'
                $dpi = [StatusTrayFixture]::GetDpiForWindow($bar)
                $preview = [Drawing.Bitmap]::new([Math]::Max($popup.Right - $bounds.Left + 8, $tool.Bounds.Right + 8), $popup.Bottom - $bounds.Top + 8)
                $graphics = [Drawing.Graphics]::FromImage($preview)
                try {
                    $graphics.CopyFromScreen($bounds.Left, $bounds.Top, 0, 0, $preview.Size)
                    $preview.Save((Join-Path (Split-Path -Parent $Report) "current-app-$dpi.png"), [Drawing.Imaging.ImageFormat]::Png)
                } finally { $graphics.Dispose(); $preview.Dispose() }
                $first = [StatusTrayFixture]::MenuState($applicationMenu, 0)
                $second = [StatusTrayFixture]::MenuState($applicationMenu, 1)
                Assert ($first -ne [uint32]::MaxValue -and $second -ne [uint32]::MaxValue -and
                    (($first -bxor $second) -band 8) -ne 0) 'The window menu did not mark the active window.'
                $choice = [uint32](($first -band 8) -ne 0)
                $label = [StatusTrayFixture]::MenuLabel($applicationMenu, $choice)
                Assert ($label -eq $windows[1].Text) 'The menu marked the wrong window as active.'
                $menuForeground = [StatusTrayFixture]::GetForegroundWindow()
                [StatusTrayFixture]::SelectMenuItem($applicationMenu, $choice, $false)
                try { Wait-DockTestState {
                        [Windows.Forms.Application]::DoEvents()
                        [StatusTrayFixture]::GetForegroundWindow() -eq $windows[1].Handle -and ![StatusTrayFixture]::IsIconic($windows[1].Handle)
                    } 'Selecting a window did not restore and activate it.'
                } catch {
                    throw "$($_.Exception.Message) Menu selected '$label' at $choice with foreground $menuForeground. Foreground $([StatusTrayFixture]::GetForegroundWindow()), target $($windows[1].Handle), minimized $([StatusTrayFixture]::IsIconic($windows[1].Handle))."
                }
                Assert-ApplicationTip "$appName`n$($windows[1].Text)"
                $windows[1].WindowState = 'Minimized'
            } finally {
                if ([StatusTrayFixture]::IsWindowVisible($applicationMenu)) {
                    [void][StatusTrayFixture]::PostMessage($bar, 0x1f, [IntPtr]::Zero, [IntPtr]::Zero)
                }
            }
        }
        $windows[1].Hide()
        Focus-ApplicationFixture $windows[0]
        Assert-ApplicationTip "$appName`n$($windows[0].Text)"
        foreach ($bar in @(Bars)) {
            # Read all three bounds together after the single-window layout has replaced the picker.
            $buttons = @(Tools $bar -Application -Actions)
            $power = $buttons | Where-Object Id -eq 0x10001
            $desktop = $buttons | Where-Object Id -eq 0x10002
            $app = $buttons | Where-Object Id -eq 0x10000
            Assert ($power -and $app -and $desktop) 'A left-side status bar button is missing.'
            Assert ($power.Bounds.Right -le $app.Bounds.Left -and $app.Bounds.Right -le $desktop.Bounds.Left) "The left-side buttons overlap or are out of order. Power ends at $($power.Bounds.Right), app spans $($app.Bounds.Left)-$($app.Bounds.Right), desktop starts at $($desktop.Bounds.Left)."
            Click-BarTool $bar $power
            Wait-DockTestState { ($script:powerMenu = Find '#32768') -and [StatusTrayFixture]::IsWindowVisible($powerMenu) } 'Power options did not open.'
            try {
                $labels = @(0, 1, 2, 4, 5 | ForEach-Object { [StatusTrayFixture]::MenuLabel($powerMenu, $_) })
                Assert (($labels -join '|') -ceq 'Lock|Sleep|Sign out|Restart|Shut down') 'The power menu is missing an action.'
                Assert ([StatusTrayFixture]::MonitorFromWindow($powerMenu, 2) -eq [StatusTrayFixture]::MonitorFromWindow($bar, 2)) 'The power menu opened on the wrong display.'
                [StatusTrayFixture]::SelectMenuItem($powerMenu, 4, $false)
                Wait-DockTestState { ($script:confirm = Find '#32770') -and [StatusTrayFixture]::IsWindowVisible($confirm) } 'Restart did not ask for confirmation.'
            } finally {
                if ([StatusTrayFixture]::IsWindowVisible($powerMenu)) { [void][StatusTrayFixture]::PostMessage($bar, 0x1f, [IntPtr]::Zero, [IntPtr]::Zero) }
                if ([StatusTrayFixture]::IsWindowVisible($confirm)) { [void](Send $confirm 0x111 7) }
            }
            Wait-DockTestState { ![StatusTrayFixture]::IsWindowVisible($confirm) } 'The restart confirmation did not cancel.'
            Click-BarTool $bar $app
            Start-Sleep -Milliseconds 250
            Assert (![StatusTrayFixture]::IsWindowVisible((Find '#32768'))) 'Closing the second window left a window picker.'
        }
        Click 404
        Assert (![StatusTrayFixture]::IsWindowEnabled((Control 405))) 'The title switch stayed enabled with the current app hidden.'
        foreach ($bar in @(Bars)) { Assert (@(Tools $bar -Application).Count -eq 0) 'Hiding the current application left a clickable area.' }
        Stop-Dock; Start-Dock
        Assert ((Send (Control 404) 0xf0).ToInt32() -eq 0) 'The current application setting did not survive restart.'
        Assert ((Send (Control 405) 0xf0).ToInt32() -eq 1) 'The title setting did not survive restart.'
        Click 404; Click 405
        if ($VerifyShowDesktop) {
            $shell = New-Object -ComObject Shell.Application
            $windows[1].WindowState = 'Normal'
            $windows[1].Show()
            Focus-ApplicationFixture $windows[0]
            Assert-ApplicationTip $appName
            $bar = Find 'WinDock.StatusBar'
            try {
                $desktop = Tools $bar -Actions | Where-Object Id -eq 0x10002
                Click-BarTool $bar $desktop
                Wait-DockTestState {
                    [Windows.Forms.Application]::DoEvents()
                    [StatusTrayFixture]::IsIconic($windows[0].Handle) -and [StatusTrayFixture]::IsIconic($windows[1].Handle)
                } 'Show Desktop did not minimize both windows.'
                Click-BarTool $bar (Tools $bar -Actions | Where-Object Id -eq 0x10002)
                Start-Sleep -Milliseconds 300
                Assert ([StatusTrayFixture]::IsIconic($windows[0].Handle) -and [StatusTrayFixture]::IsIconic($windows[1].Handle)) 'A second Show Desktop click restored windows.'
            } finally { $shell.UndoMinimizeALL() }
        }
    } finally {
        foreach ($window in $windows) { $window.Dispose() }
    }
}
function Capture-Panel([string]$name) {
    $bounds = [StatusTrayFixture+Rect]::new()
    [void][StatusTrayFixture]::GetWindowRect($panel, [ref]$bounds)
    $image = [Drawing.Bitmap]::new($bounds.Right - $bounds.Left, $bounds.Bottom - $bounds.Top)
    $graphics = [Drawing.Graphics]::FromImage($image)
    try {
        $dc = $graphics.GetHdc()
        try { Assert ([StatusTrayFixture]::PrintWindow($panel, $dc, 2)) 'Could not capture tray settings.' }
        finally { $graphics.ReleaseHdc($dc) }
        $image.Save((Join-Path (Split-Path -Parent $Report) $name), [Drawing.Imaging.ImageFormat]::Png)
    } finally { $graphics.Dispose(); $image.Dispose() }
}
function Capture-Bars {
    $index = 0
    foreach ($bar in @(Bars)) {
        $bounds = [StatusTrayFixture+Rect]::new()
        [void][StatusTrayFixture]::GetWindowRect($bar, [ref]$bounds)
        $image = [Drawing.Bitmap]::new($bounds.Right - $bounds.Left, $bounds.Bottom - $bounds.Top)
        $graphics = [Drawing.Graphics]::FromImage($image)
        try {
            $graphics.CopyFromScreen($bounds.Left, $bounds.Top, 0, 0, $image.Size)
            $image.Save((Join-Path (Split-Path -Parent $Report) "status-display-$index.png"), [Drawing.Imaging.ImageFormat]::Png)
        } finally { $graphics.Dispose(); $image.Dispose() }
        $index++
    }
}
function Activate-Fixture([bool]$contextMenu, [bool]$submenu = $false) {
    foreach ($status in @(Bars | Sort-Object { [StatusTrayFixture]::GetDpiForWindow($_) })) { Activate-FixtureOnBar $status $contextMenu $submenu }
}
function Activate-FixtureOnBar($status, [bool]$contextMenu, [bool]$submenu = $false) {
    $before = if ($contextMenu) { $fixture.ContextMenus } else { $fixture.Activations }
    $tool = @((Tools $status) | Where-Object { $_.Text -eq [StatusTrayFixture]::Label })[0]
    Assert ($null -ne $tool) 'The fixture is missing from a status bar.'
    $bounds = [StatusTrayFixture+Rect]::new()
    [void][StatusTrayFixture]::GetWindowRect($status, [ref]$bounds)
    $x = [int](($tool.Bounds.Left + $tool.Bounds.Right) / 2)
    $y = [int](($bounds.Bottom - $bounds.Top) / 2)
    $corner = [StatusTrayFixture+Point]::new()
    $corner.X = $bounds.Left + $x; $corner.Y = $bounds.Top + 1
    Assert ([StatusTrayFixture]::WindowFromPoint($corner) -eq $status) 'The transparent tray button loses its hit area around the icon.'
    if ($contextMenu) {
        [void](Send $status 0x7b $status.ToInt64() ((($bounds.Left + $x) -band 0xffff) -bor ((($bounds.Top + $y) -band 0xffff) -shl 16)))
    } else { [void](Send $status 0x202 0 ($x -bor ($y -shl 16))) }
    try {
        Wait-DockTestState {
            if ($contextMenu) { $fixture.ContextMenus -gt $before } else { $fixture.Activations -gt $before }
        } 'The top bar did not deliver the tray activation.'
    } catch {
        throw "$($_.Exception.Message) Label '$($tool.Text)', context menu $contextMenu, submenu $submenu, point $($bounds.Left + $x),$($bounds.Top + $y), status bar $status, activation counts $before/$($fixture.Activations)/$($fixture.ContextMenus)."
    }
    Assert $true 'Tray activation delivered.'
    if ($contextMenu) {
        $script:menu = [IntPtr]::Zero
        Wait-DockTestState {
            if ($fixture.MenuMode -ge 2) { $script:menu = $fixture.CustomMenu }
            else {
                $script:menu = @([StatusTrayFixture]::All($PID, '#32768', [IntPtr]::Zero) | Where-Object {
                    [StatusTrayFixture]::IsWindowVisible($_)
                } | Select-Object -First 1)[0]
            }
            $script:menu -and [StatusTrayFixture]::IsWindowVisible($script:menu)
        } 'The fixture did not show its context menu.'
        $display = @([StatusTrayFixture]::Displays() | Where-Object {
            $_.Handle -eq [StatusTrayFixture]::MonitorFromWindow($status, 2)
        })[0]
        $menuBounds = [StatusTrayFixture+Rect]::new()
        Wait-DockTestState {
            [void][StatusTrayFixture]::GetWindowRect($script:menu, [ref]$menuBounds)
            $expectedX = [Math]::Max($display.Info.Work.Left, [Math]::Min(
                $bounds.Left + $tool.Bounds.Right - ($menuBounds.Right - $menuBounds.Left),
                $display.Info.Work.Right - ($menuBounds.Right - $menuBounds.Left)))
            [Math]::Abs($menuBounds.Top - $bounds.Bottom) -le 1 -and [Math]::Abs($menuBounds.Left - $expectedX) -le 1
        } "The tray context menu did not align below the top icon on display $($display.Handle)."
        Assert ([StatusTrayFixture]::MonitorFromWindow($script:menu, 2) -eq $display.Handle) 'The menu appeared on the wrong display.'
        Assert ($menuBounds.Left -ge $display.Info.Work.Left -and $menuBounds.Right -le $display.Info.Work.Right -and
            $menuBounds.Top -ge $bounds.Bottom - 1 -and $menuBounds.Bottom -le $display.Info.Work.Bottom) 'The context menu extends beyond the display work area.'
        # Hit-test the relocated menu and execute a harmless fixture command.
        $commands = $fixture.Commands
        if ($fixture.MenuMode -ge 2) {
            $center = [StatusTrayFixture+Point]::new()
            Wait-DockTestState {
                [void][StatusTrayFixture]::GetWindowRect($script:menu, [ref]$menuBounds)
                $center.X = [int](($menuBounds.Left + $menuBounds.Right) / 2)
                $center.Y = [int](($menuBounds.Top + $menuBounds.Bottom) / 2)
                [StatusTrayFixture]::WindowFromPoint($center) -eq $script:menu
            } 'The custom menu has stale hit-test bounds.'
            Assert $true 'Custom menu hit-test bounds are correct.'
            [void](Send $script:menu 0x202 0 0x10001)
        } else {
            Wait-DockTestState {
                [void][StatusTrayFixture]::GetWindowRect($script:menu, [ref]$menuBounds)
                $item = [StatusTrayFixture]::ItemBounds($script:menu, 0)
                $item.Left -ge $menuBounds.Left -and $item.Right -le $menuBounds.Right -and
                    $item.Top -ge $menuBounds.Top -and $item.Bottom -le $menuBounds.Bottom
            } 'The moved menu has stale hit-test bounds.'
            Assert $true 'Native menu hit-test bounds are correct.'
            if ($submenu) {
                [StatusTrayFixture]::SelectMenuItem($script:menu, 1, $true)
                $script:childMenu = [IntPtr]::Zero
                Wait-DockTestState {
                    $script:childMenu = @([StatusTrayFixture]::All($PID, '#32768', [IntPtr]::Zero) | Where-Object {
                        $_ -ne $script:menu -and [StatusTrayFixture]::IsWindowVisible($_)
                    } | Select-Object -First 1)[0]
                    $script:childMenu
                } 'The relocated menu could not open its submenu.'
                $childBounds = [StatusTrayFixture+Rect]::new()
                [void][StatusTrayFixture]::GetWindowRect($script:childMenu, [ref]$childBounds)
                Assert ([StatusTrayFixture]::MonitorFromWindow($script:childMenu, 2) -eq $display.Handle) 'A submenu appeared on the wrong display.'
                Assert ($childBounds.Top -ge $menuBounds.Top -and $childBounds.Top -lt $menuBounds.Bottom) 'A submenu did not stay beside its parent menu.'
                [StatusTrayFixture]::SelectMenuItem($script:childMenu, 0, $false)
            } else { [StatusTrayFixture]::SelectMenuItem($script:menu, 0, $false) }
        }
        Wait-DockTestState { $fixture.Commands -gt $commands } 'A command in the relocated tray menu could not be selected.'
        Wait-DockTestState { ![StatusTrayFixture]::IsWindowVisible($script:menu) } 'The tray menu remained visible after selection.'
        Assert $true 'Relocated context menu selection succeeded.'
    }
}
$process = $null; $fixture = $null; $key = $null; $checks = 0
$previousDpi = [StatusTrayFixture]::SetThreadDpiAwarenessContext([IntPtr](-4))
$cursor = [StatusTrayFixture+Point]::new()
[void][StatusTrayFixture]::GetCursorPos([ref]$cursor)
$initialDisplays = @([StatusTrayFixture]::Displays())
$displayCount = $initialDisplays.Count
try {
    [IO.File]::WriteAllText($config, "[Dock]`r`nLanguage=0`r`nFollowMouseMonitor=0`r`nHideWindowsTaskbar=0`r`nStatusBarMaterial=2`r`nStatusBarOpacity=0`r`n", [Text.Encoding]::Unicode)
    $fixture = [StatusTrayFixture]::new()
    Wait-DockTestState {
        $script:key = Get-ChildItem -LiteralPath 'HKCU:\Control Panel\NotifyIconSettings' | Where-Object {
            $values = Get-ItemProperty -LiteralPath $_.PSPath
            $values.IconGuid -and [guid]$values.IconGuid -eq $fixture.IconGuid -and $values.ExecutablePath
        } | Select-Object -First 1
        $null -ne $key
    } 'Explorer did not register the fixture.'
    Set-ItemProperty -LiteralPath $key.PSPath -Name IsPromoted -Type DWord -Value 0
    $fixture.Reregister()
    Set-ItemProperty -LiteralPath $key.PSPath -Name InitialTooltip -Type String -Value ([StatusTrayFixture]::Label)
    Start-Dock
    if (!$SkipCurrentApplication) { Test-CurrentApplication }
    if ($CurrentApplicationOnly) {
        Stop-Dock
        $result = [pscustomobject]@{ passed = $true; checks = $checks; displays = $displayCount; profile = $profile }
        $result | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Report -Encoding utf8
        $result
        return
    }
    Assert ((Row) -ne [IntPtr]::Zero) 'The active folded icon is missing from Settings.'
    Assert ([StatusTrayFixture]::IsWindowEnabled((Row))) 'A Windows-folded icon should remain configurable in Nuvio.'
    Assert ((Send (Row) 0xf0).ToInt32() -eq 1) 'An icon should default to enabled in Nuvio regardless of Windows visibility.'
    $foldedCount = Count-Icons
    [void](Send (Row) 0xf5)
    Assert ((Count-Icons) -eq $foldedCount) 'Changing a Nuvio selection exposed a Windows-folded icon.'
    Assert ((Get-ItemProperty -LiteralPath $key.PSPath).IsPromoted -eq 0) 'Changing a Nuvio selection changed Windows tray visibility.'
    [void](Send (Row) 0xf5)
    Remove-ItemProperty -LiteralPath $key.PSPath -Name IsPromoted
    Refresh-Tray
    Assert ([StatusTrayFixture]::IsWindowEnabled((Row))) 'A missing Windows visibility preference should not prevent configuring Nuvio.'
    Assert ((Count-Icons) -eq $foldedCount) 'A missing Windows visibility preference exposed an overflow icon.'
    $overflow = [StatusTrayFixture]::FindWindow('TopLevelWindowForOverflowXamlIsland', $null)
    if (![StatusTrayFixture]::IsWindowVisible($overflow)) {
        $tray = [System.Windows.Automation.AutomationElement]::FromHandle([StatusTrayFixture]::FindWindow('Shell_TrayWnd', $null))
        $condition = [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::AutomationIdProperty, 'SystemTrayIcon')
        $expand = $tray.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $condition)
        if ($null -ne $expand) {
            $invoke = $expand.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
            $invoke.Invoke()
            try {
                Refresh-Tray
                Assert ([StatusTrayFixture]::IsWindowEnabled((Row))) 'Opening overflow disabled the Nuvio selection.'
                Assert ((Count-Icons) -eq $foldedCount) 'Opening overflow exposed folded icons in the top bar.'
            } finally { $invoke.Invoke() }
        }
    }
    Set-ItemProperty -LiteralPath $key.PSPath -Name IsPromoted -Type DWord -Value 1
    $fixture.Reregister(); Refresh-Tray
    Assert-Bars
    [void][StatusTrayFixture]::PostMessage($main, 0x7e, [IntPtr]::Zero, [IntPtr]::Zero)
    foreach ($bar in @(Bars)) { [void](Send $bar 0x2e0) }
    Start-Sleep -Milliseconds 500
    Assert-Bars
    [void](Send $main ([StatusTrayFixture]::RegisterWindowMessage('TaskbarCreated')))
    Wait-DockTestState {
        $displays = @([StatusTrayFixture]::Displays())
        @($displays | Where-Object { $_.Info.Work.Top -eq $_.Info.Bounds.Top }).Count -eq 0
    } 'Explorer did not restore the status bar work areas after TaskbarCreated.'
    Assert-Bars
    Assert ([StatusTrayFixture]::IsWindowEnabled((Row))) 'The Windows-promoted icon switch did not become available.'
    Assert ((Send (Row) 0xf0).ToInt32() -eq 1) 'Promoted icons should default to enabled.'
    Assert ((Count-Icons) -eq $foldedCount + 1) 'The promoted icon did not appear in the top bar.'
    $initialYellow = Get-FixtureColor ([StatusTrayFixture]::Label)
    Assert ($fixture.Modify($true)) 'Changing a notification failed.'
    Refresh-Tray
    Assert ((Get-FixtureColor 'Nuvio live warning') -gt $initialYellow + 4) 'The live warning icon did not replace the information icon.'
    Assert ($fixture.Modify($false)) 'Restoring the notification failed.'
    Refresh-Tray
    Assert ((Get-FixtureColor ([StatusTrayFixture]::Label)) -le $initialYellow + 4) 'The original icon was not restored.'
    Capture-Bars
    Activate-Fixture $false
    Activate-Fixture $true
    Activate-Fixture $true $true
    $fixture.MenuMode = 2
    Activate-Fixture $true
    foreach ($mode in @(3, 4)) {
        $fixture.MenuMode = $mode
        Activate-Fixture $true
        Stop-Dock; Start-Dock
        Activate-Fixture $true
    }
    $fixture.MenuMode = 1
    $fixture.Version4 = $false
    $fixture.Reregister(); Refresh-Tray
    Activate-Fixture $true
    $fixture.Version4 = $true
    $fixture.Reregister(); Refresh-Tray
    Click 403
    Assert ((Count-Icons) -eq $foldedCount + 1) 'Hiding the Nuvio icon changed Windows tray filtering.'
    Activate-Fixture $false
    Activate-Fixture $true
    [void](Send (Row) 0xf5)
    Assert ((Count-Icons) -eq $foldedCount) 'Disabling one icon did not update the top bar immediately.'
    Assert ([StatusTrayFixture]::GetPrivateProfileInt('StatusBarTrayIcons', $key.PSChildName, -1, $config) -eq 0) 'The per-icon preference was not saved.'
    Stop-Dock; Start-Dock
    Assert ((Send (Control 403) 0xf0).ToInt32() -eq 0) 'The Nuvio icon visibility did not survive restart.'
    Assert ((Send (Row) 0xf0).ToInt32() -eq 0) 'The per-icon choice did not survive restart.'
    Assert ((Count-Icons) -eq $foldedCount) 'A disabled icon returned after restart.'
    Capture-Panel 'settings-top.png'
    [void](Send $panel 0x115 7 ((Control 366).ToInt64()))
    $viewport = [StatusTrayFixture+Rect]::new(); $last = [StatusTrayFixture+Rect]::new()
    [void][StatusTrayFixture]::GetWindowRect((Control 367), [ref]$viewport)
    $lastControl = 1000
    while ((Control ($lastControl + 1)) -ne [IntPtr]::Zero) { $lastControl++ }
    [void][StatusTrayFixture]::GetWindowRect((Control $lastControl), [ref]$last)
    Assert ($last.Top -ge $viewport.Top -and $last.Bottom -le $viewport.Bottom) 'The final icon row cannot be reached by scrolling.'
    Assert ([Math]::Abs(($last.Bottom - $last.Top) * 96 / [StatusTrayFixture]::GetDpiForWindow($panel) - 56) -le 1) 'Tray icon rows have the wrong DPI-scaled height.'
    Capture-Panel 'settings-tray-list.png'
    [void](Send $panel 0x115 6 ((Control 366).ToInt64()))
    Click 398; Click 398; Refresh-Tray
    Assert ((Send (Row) 0xf0).ToInt32() -eq 0) 'Toggling tray mirroring lost a per-icon choice.'
    [void](Send (Row) 0xf5)
    Assert ((Count-Icons) -eq $foldedCount + 1) 'Re-enabling an individual icon did not update the top bar.'
    Click 200; Click 245; Refresh-Tray
    try {
        Assert ((Count-Icons) -eq $foldedCount + 1) 'Auto-hiding the Windows taskbar changed icon filtering.'
        Click 202
        Activate-Fixture $false
        Activate-Fixture $true
        Click 200
    }
    finally { Click 245; Click 202 }
    Set-ItemProperty -LiteralPath $key.PSPath -Name IsPromoted -Type DWord -Value 0
    $fixture.Reregister(); Refresh-Tray
    Assert ([StatusTrayFixture]::IsWindowEnabled((Row))) 'The icon became unavailable for Nuvio after Windows folded it.'
    Assert ((Count-Icons) -eq $foldedCount) 'An icon folded by Windows remained in the top bar.'
    Set-ItemProperty -LiteralPath $key.PSPath -Name IsPromoted -Type DWord -Value 1
    $fixture.Reregister(); Refresh-Tray
    [void](Send (Row) 0xf5)
    Click 201; Click 216; Click 202
    [void](Send $panel 0x115 7 ((Control 366).ToInt64()))
    $guid = $fixture.IconGuid
    $fixture.Dispose(); $fixture = $null; Refresh-Tray
    Assert ((Row) -ne [IntPtr]::Zero) 'A previously recorded application disappeared after exit.'
    Assert ([StatusTrayFixture]::IsWindowEnabled((Row))) 'An offline application could not be configured in Nuvio.'
    Assert ((Send (Row) 0xf0).ToInt32() -eq 0) 'An offline application lost its saved Nuvio selection.'
    Assert ([StatusTrayFixture]::GetPrivateProfileInt('StatusBarTrayIcons', $key.PSChildName, -1, $config) -eq 0) 'An exited application lost its saved preference.'
    [void](Send (Row) 0xf5)
    Assert ([StatusTrayFixture]::GetPrivateProfileInt('StatusBarTrayIcons', $key.PSChildName, -1, $config) -eq 1) 'An offline selection was not saved.'
    $fixture = [StatusTrayFixture]::new($guid); Refresh-Tray
    Assert ((Row) -ne [IntPtr]::Zero) 'A returning application is missing from Settings.'
    Assert ((Send (Row) 0xf0).ToInt32() -eq 1) 'A returning application lost its offline selection.'
    Assert ((Count-Icons) -eq $foldedCount + 1) 'An enabled icon did not appear when its application returned.'
    [void](Send (Row) 0xf5)
    Assert ((Count-Icons) -eq $foldedCount) 'Disabling a returning application did not hide its icon.'
    [void](Send $panel 0x115 6 ((Control 366).ToInt64()))
    foreach ($cycle in 1..3) {
        Click 387
        Assert (@(Bars).Count -eq 0) 'Disabling the status bar left windows on a display.'
        foreach ($display in @([StatusTrayFixture]::Displays())) {
            $before = @($initialDisplays | Where-Object { $_.Handle -eq $display.Handle })[0]
            Assert ($display.Info.Work.Top -eq $before.Info.Work.Top) 'Disabling left a reserved work area on a display.'
        }
        Click 387
        Assert-Bars
        Refresh-Tray
        Assert ((Count-Icons) -eq $foldedCount) 'Recreating the status bars lost the shared icon preference.'
    }
    Stop-Dock
    foreach ($display in @([StatusTrayFixture]::Displays())) {
        $before = @($initialDisplays | Where-Object { $_.Handle -eq $display.Handle })[0]
        Assert ($display.Info.Work.Top -eq $before.Info.Work.Top) 'Exiting left a reserved work area on a display.'
    }
    $result = [pscustomobject]@{ passed = $true; checks = $checks; displays = $displayCount; profile = $profile }
    $result | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Report -Encoding utf8
    $result
} finally {
    if ($process -and !$process.HasExited) { Stop-Dock }
    if ($fixture) { $fixture.Dispose() }
    if ($key) {
        # Delete only the registry record owned by this test's unique icon GUID.
        Remove-Item -LiteralPath $key.PSPath -ErrorAction SilentlyContinue
    }
    [void][StatusTrayFixture]::SetCursorPos($cursor.X, $cursor.Y)
    if ($previousDpi -ne [IntPtr]::Zero) { [void][StatusTrayFixture]::SetThreadDpiAwarenessContext($previousDpi) }
}
