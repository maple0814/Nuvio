param([string]$Report = '', [ValidateSet('release','debug')][string]$Preset = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\tray-icon\tray.json' }
$outputFolder=[IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report))
[void][IO.Directory]::CreateDirectory($outputFolder)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class TrayProbe {
    public static readonly Guid IconGuid = new Guid("E958F320-C465-49C1-8A2A-F2A285FBA7B8");
    public delegate bool Enumerator(IntPtr window, IntPtr extra);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X,Y; }
    [StructLayout(LayoutKind.Sequential)] public struct Identity { public uint Size; public IntPtr Window; public uint Id; public Guid Guid; }
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] public struct Notification {
        public uint Size; public IntPtr Window; public uint Id,Flags,Callback; public IntPtr Icon;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)] public string Tip;
        public uint State,StateMask;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=256)] public string Info;
        public uint Version;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=64)] public string Title;
        public uint InfoFlags; public Guid Guid; public IntPtr Balloon;
    }
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator callback,IntPtr extra);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out uint process);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window,StringBuilder text,int count);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr window,StringBuilder text,int count);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr window,uint message,IntPtr wparam,IntPtr lparam);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window,uint message,IntPtr wparam,IntPtr lparam);
    [DllImport("user32.dll", EntryPoint="GetDlgItem")] static extern IntPtr NativeGetDlgItem(IntPtr window,int id);
    public static IntPtr GetDlgItem(IntPtr window,int id) {
        IntPtr control=NativeGetDlgItem(window,id);
        return control!=IntPtr.Zero ? control : NativeGetDlgItem(NativeGetDlgItem(window,367),id);
    }
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process,uint flags);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window,out Rect bounds);
    [DllImport("user32.dll")] public static extern bool GetMenuItemRect(IntPtr window,IntPtr menu,uint item,out Rect bounds);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr window,string name);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window,IntPtr dc,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] public static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr menu,uint position,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetMenuString(IntPtr menu,uint position,StringBuilder text,int count,uint flags);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileString(string section,string key,string value,string path);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section,string key,int fallback,string path);
    [DllImport("shell32.dll")] static extern int Shell_NotifyIconGetRect(ref Identity identity,out Rect bounds);
    [DllImport("shell32.dll",CharSet=CharSet.Unicode)] static extern bool Shell_NotifyIcon(uint message,ref Notification data);
    public static bool IconExists() {
        var identity=new Identity{Size=(uint)Marshal.SizeOf(typeof(Identity)),Guid=IconGuid};
        Rect bounds; return Shell_NotifyIconGetRect(ref identity,out bounds)>=0;
    }
    public static bool DeleteIcon() {
        var data=new Notification{Size=(uint)Marshal.SizeOf(typeof(Notification)),Flags=0x20,Guid=IconGuid};
        return Shell_NotifyIcon(2,ref data);
    }
    public static IntPtr Find(int process,string className) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((window,extra)=>{ uint id; GetWindowThreadProcessId(window,out id);
            if(id==(uint)process) { var name=new StringBuilder(128); GetClassName(window,name,128);
                if(name.ToString()==className) {found=window;return false;} } return true;},IntPtr.Zero);
        return found;
    }
}
'@
function Send($window,[uint32]$message,[long]$wparam=0,[long]$lparam=0) { [TrayProbe]::SendMessage($window,$message,[IntPtr]$wparam,[IntPtr]$lparam) }
function Post($window,[uint32]$message,[long]$wparam=0,[long]$lparam=0) { [void][TrayProbe]::PostMessage($window,$message,[IntPtr]$wparam,[IntPtr]$lparam) }
function Click($panel,[int]$id) { [void](Send ([TrayProbe]::GetDlgItem($panel,$id)) 0xf5) }
function Assert($condition,[string]$message) { if (!$condition) { throw $message }; $script:checks++ }
function Assert-Icon([bool]$enabled,[string]$message) {
    foreach ($attempt in 1..20) { if ([TrayProbe]::IconExists() -eq $enabled) { Assert $true $message; return }; Start-Sleep -Milliseconds 100 }
    throw $message
}
function Find-Window([string]$className) {
    foreach ($attempt in 1..40) { $window=[TrayProbe]::Find($script:process.Id,$className); if ($window -ne [IntPtr]::Zero) { return $window }; Start-Sleep -Milliseconds 50 }
    throw "Missing window: $className"
}
function Start-Dock {
    $script:process=Start-DockTestProcess $exe $profile
    $script:main=Find-Window 'WinDock.VisualPrototype'
    Start-Sleep -Milliseconds 300
    Assert (!$script:process.HasExited) 'Dock failed to start.'
}
function Stop-Dock {
    Post $main 0x10
    Assert ($process.WaitForExit(5000)) 'Dock did not close normally.'
    Assert-Icon $false 'The tray icon remained after a normal exit.'
}
function Open-Panel { [void](Send $main 0x111 12); Find-Window 'WinDock.Settings' }
function Set-Tray($panel,[bool]$enabled) {
    Click $panel 205
    $control=[TrayProbe]::GetDlgItem($panel,280)
    Assert ($control -ne [IntPtr]::Zero) 'The tray toggle is missing from Behavior.'
    if (((Send $control 0xf0).ToInt64() -ne 0) -ne $enabled) { Click $panel 280 }
    Assert ([TrayProbe]::GetPrivateProfileInt('Dock','ShowTrayIcon',-1,$config) -eq [int]$enabled) 'The tray preference was not saved.'
    Assert-Icon $enabled 'The real Shell tray state differs from the preference.'
}
function Measure-TrayResources {
    $steady=@(foreach($sample in 1..20) {
        Start-Sleep -Milliseconds 50
        [pscustomobject]@{gdi=[TrayProbe]::GetGuiResources($process.Handle,0);user=[TrayProbe]::GetGuiResources($process.Handle,1)}
    })
    [pscustomobject]@{gdi=($steady.gdi | Measure-Object -Minimum).Minimum;user=($steady.user | Measure-Object -Minimum).Minimum;
        gdi_peak=($steady.gdi | Measure-Object -Maximum).Maximum;user_peak=($steady.user | Measure-Object -Maximum).Maximum}
}
function Sample-ToggleBatch($panel) {
    foreach($iteration in 1..10) { Set-Tray $panel $false; Set-Tray $panel $true }
    Assert ([TrayProbe]::IsWindowVisible($panel)) 'The same Settings window must stay open during the tray toggle samples.'
    Measure-TrayResources
}
function Open-TrayMenu([string]$language='en') {
    Wait-DockTestState { [TrayProbe]::GetProp($main,'WinDock.TestMenuOpen') -eq [IntPtr]::Zero } 'Previous Dock menu command did not finish.'
    Post $main 0x8006 1310740 (0x10000 -bor 0x7b)
    $popup=Find-Window '#32768'
    Wait-DockTestState { (Send $popup 0x1e1) -ne [IntPtr]::Zero } 'Tray menu did not finish initializing.'
    $menu=Send $popup 0x1e1
    $labels=@()
    for($i=0;$i -lt [TrayProbe]::GetMenuItemCount($menu);$i++) {
        $text=[Text.StringBuilder]::new(256)
        [void][TrayProbe]::GetMenuString($menu,$i,$text,$text.Capacity,0x400)
        if($text.Length) { $labels += $text.ToString() }
    }
    $settingsLabel=if($language -eq 'en'){'Settings...'}else{'设置...'}
    $quitLabel=if($language -eq 'en'){'Quit Nuvio'}else{'退出 Nuvio'}
    Assert ($labels -contains $settingsLabel -and $labels -contains $quitLabel) "Tray menu is missing Settings or Quit. Actual labels: $($labels -join '|')"
    Assert ($labels.Count -eq 5) 'The tray menu should have five global actions.'
    $expected=if($language -eq 'en'){@('Manage pinned apps...','Automatically hide Dock','Settings...','Task Manager','Quit Nuvio')}else{@('管理固定应用...','自动隐藏 Dock','设置...','任务管理器','退出 Nuvio')}
    Assert (($labels -join '|') -eq ($expected -join '|')) 'The tray menu does not match the consolidated Dock menu.'
    Assert ([TrayProbe]::GetProp($popup,'WinDock.GlassBackdrop') -eq [IntPtr]::Zero) 'The tray menu must be opaque for every Dock material.'
    $bounds=[TrayProbe+Rect]::new(); [void][TrayProbe]::GetWindowRect($popup,[ref]$bounds)
    $scale=[TrayProbe]::GetDpiForWindow($popup)/96.0
    Assert (($bounds.Right-$bounds.Left)/$scale -ge 240 -and ($bounds.Right-$bounds.Left)/$scale -le 265) 'The tray menu width is not compact.'
    $row=[TrayProbe+Rect]::new(); [void][TrayProbe]::GetMenuItemRect($popup,$menu,0,[ref]$row)
    Assert ([Math]::Abs(($row.Bottom-$row.Top)/$scale-28) -le 1) 'Tray rows should be 28 DIP high.'
    return $popup
}
function Capture-Menu($popup,[string]$name,[int]$row=0,[int]$expected=0x252525) {
    $bounds=[TrayProbe+Rect]::new(); [void][TrayProbe]::GetWindowRect($popup,[ref]$bounds)
    $image=[Drawing.Bitmap]::new($bounds.Right-$bounds.Left,$bounds.Bottom-$bounds.Top,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics=[Drawing.Graphics]::FromImage($image)
    try {
        $dc=$graphics.GetHdc()
        try { Assert ([TrayProbe]::PrintWindow($popup,$dc,2)) 'Could not capture the tray menu.' }
        finally { $graphics.ReleaseHdc($dc) }
        $image.Save((Join-Path $outputFolder "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
        $menu=Send $popup 0x1e1; $item=[TrayProbe+Rect]::new()
        [void][TrayProbe]::GetMenuItemRect($popup,$menu,$row,[ref]$item)
        $inset=[int](10*[TrayProbe]::GetDpiForWindow($popup)/96.0)
        $color=$image.GetPixel($item.Right-$bounds.Left-$inset,[int](($item.Top+$item.Bottom)/2-$bounds.Top)).ToArgb() -band 0xffffff
        Assert ($color -eq $expected) "Tray menu $name did not use the expected opaque surface: $color."
        $frame=$image.GetPixel([int]($image.Width/2),0).ToArgb() -band 0xffffff
        Assert ($frame -eq 0x3f3f3f) 'The tray menu still has a bright native frame.'
        $process.Refresh(); $script:menuMemory+=$process.WorkingSet64
    } finally { $graphics.Dispose(); $image.Dispose() }
}
function Close-Menu($popup) {
    Post $popup 0x100 0x1b
    foreach($attempt in 1..20) {
        Start-Sleep -Milliseconds 50
        if([TrayProbe]::Find($process.Id,'#32768') -eq [IntPtr]::Zero -and
            [TrayProbe]::GetProp($main,'WinDock.TestMenuOpen') -eq [IntPtr]::Zero) { return }
    }
    throw 'Escape did not dismiss the tray menu.'
}
$folder=New-DockTestProfile $exe $Report
$profile=$folder; $config=Join-Path $folder 'prototype.ini'; $pins=Join-Path $folder 'pins.ini'
if ([TrayProbe]::GetPrivateProfileInt('Dock','TaskbarOverride',0,$config)) { throw 'Recover the taskbar before testing.' }
$checks=0; $process=$null; $main=[IntPtr]::Zero; $menuMemory=@()
$originalCursor=[TrayProbe+Point]::new()
[void][TrayProbe]::GetCursorPos([ref]$originalCursor)
try {
    [void][TrayProbe]::SetCursorPos(0,0)
    [void][IO.Directory]::CreateDirectory($folder)
    [IO.File]::WriteAllText($config,"[Dock]`r`nLanguage=0`r`nShowTrayIcon=0`r`nHideWindowsTaskbar=0`r`nAutoHide=0`r`n",[Text.Encoding]::Unicode)
    Start-Dock
    Assert-Icon $false 'A disabled tray icon appeared at startup.'
    $panel=Open-Panel
    Set-Tray $panel $true
    $label=[Text.StringBuilder]::new(256)
    [void][TrayProbe]::GetWindowText([TrayProbe]::GetDlgItem($panel,280),$label,$label.Capacity)
    Assert ($label.ToString() -eq 'Show tray icon') 'English tray label is incorrect.'
    Click $panel 201; Click $panel 216; Click $panel 205
    [void]$label.Clear(); [void][TrayProbe]::GetWindowText([TrayProbe]::GetDlgItem($panel,280),$label,$label.Capacity)
    Assert ($label.ToString() -eq '显示托盘图标') 'Chinese tray label is incorrect.'
    Click $panel 201; Click $panel 215
    Set-Tray $panel $true
    [void](Sample-ToggleBatch $panel)
    $toggleSamples=@(foreach($batch in 1..3) { Sample-ToggleBatch $panel })
    Write-Host "Tray toggle resources: $($toggleSamples | ConvertTo-Json -Compress)"
    $gdi=$toggleSamples[0].gdi; $user=$toggleSamples[0].user
    $gdiAfter=$toggleSamples[-1].gdi; $userAfter=$toggleSamples[-1].user
    foreach($sample in $toggleSamples[1..2]) {
        Assert ($sample.gdi -le $gdi) "GDI resources grew after the warm-up batch: $gdi -> $($sample.gdi)."
        Assert ($sample.user -le $user) "USER resources grew after the warm-up batch: $user -> $($sample.user)."
    }
    [void](Send $panel 0x10)
    foreach($event in @(0x400,0x401)) {
        Post $main 0x8006 1310740 (0x10000 -bor $event)
        $panel=Find-Window 'WinDock.Settings'
        Assert ($panel -ne [IntPtr]::Zero) 'Tray mouse/keyboard activation did not open Settings.'
        [void](Send $panel 0x10)
    }
    # The first action opens the actual pin manager, both from closed Settings and another page.
    foreach($existing in @($false,$true)) {
        if($existing) { $panel=Open-Panel; Click $panel 201 }
        $popup=Open-TrayMenu
        $menu=Send $popup 0x1e1
        Post $popup 0x100 0x28
        Wait-DockTestState { ([TrayProbe]::GetMenuState($menu,0,0x400) -band 0x80) -ne 0 } 'Down did not select Manage pinned apps.'
        Post $popup 0x100 0x0d
        $manager=Find-Window 'WinDock.Settings'
        Wait-DockTestState { [TrayProbe]::IsWindowVisible([TrayProbe]::GetDlgItem($manager,270)) } 'Manage pinned apps did not finish opening Pinned apps.'
        Assert ([TrayProbe]::IsWindowVisible([TrayProbe]::GetDlgItem($manager,270))) 'Manage pinned apps did not navigate directly to Pinned apps.'
        Assert ([TrayProbe]::IsWindowVisible([TrayProbe]::GetDlgItem($manager,316))) 'The pin manager is missing Add apps.'
        if($existing) { Assert ($manager -eq $panel) 'Manage pinned apps created a duplicate Settings window.' }
        [void](Send $manager 0x10)
    }
    $popup=Open-TrayMenu
    Capture-Menu $popup 'tray-menu-en'
    $menu=Send $popup 0x1e1
    Assert (([TrayProbe]::GetMenuState($menu,1,0) -band 8) -eq 0) 'Auto-hide should start unchecked.'
    Post $popup 0x100 0x28; Start-Sleep -Milliseconds 80
    Post $popup 0x100 0x28; Start-Sleep -Milliseconds 80
    Assert (([TrayProbe]::GetMenuState($menu,2,0x400) -band 0x80) -ne 0) 'Keyboard navigation did not skip the separator.'
    Capture-Menu $popup 'tray-menu-en-selected' 2 0x393939
    Post $popup 0x100 0x0d; Start-Sleep -Milliseconds 150
    Assert ([TrayProbe]::GetPrivateProfileInt('Dock','AutoHide',0,$config) -eq 1) 'The tray Auto-hide command did not execute.'
    $popup=Open-TrayMenu; $menu=Send $popup 0x1e1
    Assert (([TrayProbe]::GetMenuState($menu,1,0) -band 8) -ne 0) 'The tray Auto-hide checkmark did not update.'
    Capture-Menu $popup 'tray-menu-en-checked'; Close-Menu $popup
    $panel=Open-Panel; Click $panel 201; Click $panel 216; [void](Send $panel 0x10)
    $popup=Open-TrayMenu 'zh'
    Capture-Menu $popup 'tray-menu-zh'
    Post $popup 0x100 0x26; Start-Sleep -Milliseconds 100
    Capture-Menu $popup 'tray-menu-zh-selected' 7 0x393939
    Close-Menu $popup
    $panel=Open-Panel; Click $panel 201; Click $panel 215; [void](Send $panel 0x10)
    foreach($mode in 0..2) {
        $panel=Open-Panel; Click $panel 201; Click $panel (252+$mode); [void](Send $panel 0x10)
        $popup=Open-TrayMenu; Capture-Menu $popup "tray-menu-material-$mode"; Close-Menu $popup
    }
    Start-Sleep -Milliseconds 250
    foreach($iteration in 1..10) { $popup=Open-TrayMenu; Close-Menu $popup }
    $menuResources=Measure-TrayResources
    $menuGdi=$menuResources.gdi; $menuUser=$menuResources.user
    foreach($iteration in 1..10) { $popup=Open-TrayMenu; Close-Menu $popup }
    Start-Sleep -Milliseconds 250
    $menuResourcesAfter=Measure-TrayResources
    $menuGdiAfter=$menuResourcesAfter.gdi; $menuUserAfter=$menuResourcesAfter.user
    Assert ($menuGdiAfter -le $menuGdi) "GDI resources grew across repeated menus: $menuGdi -> $menuGdiAfter."
    Assert ($menuUserAfter -le $menuUser) "USER resources grew across repeated menus: $menuUser -> $menuUserAfter."
    Assert ([TrayProbe]::Find($process.Id,'#32768') -eq [IntPtr]::Zero) 'Escape did not dismiss the tray menu.'
    Assert-Icon $true 'Canceling the tray menu removed the icon.'
    Assert ([TrayProbe]::DeleteIcon()) 'Could not simulate Shell icon loss.'
    Assert-Icon $false 'The simulated Shell icon loss failed.'
    $shellCreated=[TrayProbe]::RegisterWindowMessage('TaskbarCreated')
    [void](Send $main $shellCreated)
    Assert-Icon $true 'The icon did not recover after a Shell-created notification.'
    [void](Send $main $shellCreated)
    Assert-Icon $true 'A repeated Shell-created notification lost the icon.'
    Stop-Dock; Start-Dock
    Assert-Icon $true 'The enabled preference did not survive restart.'
    $panel=Open-Panel; Set-Tray $panel $false; [void](Send $panel 0x10)
    [void](Send $main $shellCreated)
    Assert-Icon $false 'Shell recovery overrode the disabled preference.'
    Post $main 0x8006 1310740 (0x10000 -bor 0x400)
    Start-Sleep -Milliseconds 100
    Assert ([TrayProbe]::Find($process.Id,'WinDock.Settings') -eq [IntPtr]::Zero) 'A stale disabled-icon notification opened Settings.'
    Stop-Dock; Start-Dock
    Assert-Icon $false 'The disabled preference did not survive restart.'
    $panel=Open-Panel; Set-Tray $panel $true; [void](Send $panel 0x10)
    $popup=Open-TrayMenu
    $menu=Send $popup 0x1e1
    Post $popup 0x100 0x26
    Start-Sleep -Milliseconds 150
    $last=[TrayProbe]::GetMenuItemCount($menu)-1
    Assert (([TrayProbe]::GetMenuState($menu,$last,0x400) -band 0x80) -ne 0) 'Keyboard navigation did not select the tray Quit command.'
    Post $popup 0x100 0x0d
    Assert ($process.WaitForExit(5000)) 'Quit Nuvio from the tray menu did not exit.'
    Assert-Icon $false 'Quitting from the tray menu left an icon behind.'
    Assert ([TrayProbe]::WritePrivateProfileString('Dock','ShowTrayIcon',$null,$config)) 'Could not prepare a missing tray preference.'
    Start-Dock; Assert-Icon $true 'A missing tray preference should default to enabled.'; Stop-Dock
    foreach ($iteration in 1..10) {
        Start-Dock
        $panel=Open-Panel
        Click $panel 202
        Click $panel 387
        Click $panel 387
        # Closing immediately can reenter an outstanding Shell appbar call.
        [void](Send $main 0x10)
        Assert ($process.WaitForExit(5000)) 'Toggling the top status bar before exit left Nuvio running.'
        Assert ($process.ExitCode -eq 0) 'Toggling the top status bar before exit caused an application error.'
        Assert-Icon $false 'The tray icon remained after the status bar exit regression test.'
    }
    foreach ($iteration in 1..3) {
        $process=Start-DockTestProcess $exe $profile
        $clock=[Diagnostics.Stopwatch]::StartNew()
        do {
            $main=[TrayProbe]::Find($process.Id,'WinDock.VisualPrototype')
        } while ($main -eq [IntPtr]::Zero -and !$process.HasExited -and $clock.ElapsedMilliseconds -lt 5000)
        Assert ($main -ne [IntPtr]::Zero) 'The Dock window was not created during the startup exit regression test.'
        [void](Send $main 0x10)
        Assert ($process.WaitForExit(5000)) 'Closing Nuvio during startup left it running.'
        Assert ($process.ExitCode -eq 0) 'Closing Nuvio during startup caused an application error.'
        Assert-Icon $false 'The tray icon remained after the startup exit regression test.'
    }
    $result=[ordered]@{passed=$true;checks=$checks;activation='mouse and keyboard callbacks';menu='compact opaque charcoal; English/Chinese, all Dock materials, keyboard selection, checkmark, toggle, Escape, Quit';menu_peak_working_set=($menuMemory|Measure-Object -Maximum).Maximum;menu_gdi_before=$menuGdi;menu_gdi_after=$menuGdiAfter;menu_user_before=$menuUser;menu_user_after=$menuUserAfter;lifecycle='real Shell add/delete, toggle, normal exit, tray-menu exit';restart='enabled, disabled and missing preferences';shell_recovery='simulated icon loss and repeated TaskbarCreated messages; Explorer was not restarted';gdi_before=$gdi;gdi_after=$gdiAfter;user_before=$user;user_after=$userAfter;toggle_batches=$toggleSamples}
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report)))
    $result | ConvertTo-Json | Set-Content -LiteralPath $Report -Encoding utf8
    $result
} finally {
    [void][TrayProbe]::SetCursorPos($originalCursor.X,$originalCursor.Y)
    if($process -and !$process.HasExited) {
        $popup=[TrayProbe]::Find($process.Id,'#32768'); if($popup -ne [IntPtr]::Zero) { Post $popup 0x100 0x1b; Start-Sleep -Milliseconds 100 }
        Post $main 0x10
        if(!$process.WaitForExit(5000)) { throw "Tray test instance did not close: $profile" }
    }
}
