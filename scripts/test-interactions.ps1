param([string]$Report = '', [ValidateSet('release','debug')][string]$Preset = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\refinement\interactions.json' }
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class InteractionProbe {
    public delegate bool Enumerator(IntPtr h, IntPtr p);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X,Y; }
    [StructLayout(LayoutKind.Sequential)] public struct Monitor { public int Size; public Rect Bounds,Work; public uint Flags; }
    [DllImport("user32.dll")] static extern bool EnumWindows(Enumerator f, IntPtr p);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s,int n);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s,int n);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode,EntryPoint="SendMessageW")] public static extern IntPtr SendText(IntPtr h,uint m,IntPtr w,string l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h,int id);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out Rect r);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] public static extern uint GetMenuItemID(IntPtr menu,int position);
    [DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr menu,uint position,uint flags);
    [DllImport("user32.dll")] public static extern bool GetMenuItemRect(IntPtr window,IntPtr menu,uint position,out Rect rect);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags,uint x,uint y,uint data,UIntPtr extra);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetMenuString(IntPtr menu,uint position,StringBuilder text,int count,uint flags);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window,IntPtr dc,uint flags);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h,IntPtr after,int x,int y,int w,int height,uint flags);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr h,string name);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern bool SetWindowText(IntPtr h,string text);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll",EntryPoint="GetWindowLongPtrW")] public static extern IntPtr GetWindowLongPtr(IntPtr h,int index);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr h,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern bool GetMonitorInfo(IntPtr h,ref Monitor m);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section,string key,int fallback,string path);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern uint GetPrivateProfileString(string section,string key,string fallback,StringBuilder value,uint size,string path);
    public static string Read(string path,string section,string key) {
        var s=new StringBuilder(32768); GetPrivateProfileString(section,key,"",s,(uint)s.Capacity,path); return s.ToString();
    }
    public static IntPtr Find(int process,string cls) {
        return Find(process,cls,null);
    }
    public static IntPtr Find(int process,string cls,string caption) {
        IntPtr result=IntPtr.Zero;
        EnumWindows((h,p)=>{uint id; GetWindowThreadProcessId(h,out id); var s=new StringBuilder(128); GetClassName(h,s,128);
            if(id==(uint)process && s.ToString()==cls){
                if(caption!=null) { var title=new StringBuilder(256); GetWindowText(h,title,256); if(title.ToString()!=caption) return true; }
                result=h;return false;
            } return true;},IntPtr.Zero); return result;
    }
}
'@
function Send($h,[uint32]$m,[long]$w=0,[long]$l=0) { [InteractionProbe]::SendMessage($h,$m,[IntPtr]$w,[IntPtr]$l) }
function Click($h,$id) { [void](Send ([InteractionProbe]::GetDlgItem($h,$id)) 0xf5) }
function Assert($condition,$message) { if (!$condition) { throw $message }; $script:checks++ }
function Pins {
    $count=[InteractionProbe]::GetPrivateProfileInt('Pins','Count',0,$pinsFile)
    for ($i=0;$i -lt $count;$i++) { [InteractionProbe]::Read($pinsFile,"Item$i",'Target') }
}
function Position([int]$index) {
    [void](Send $main 0x2a3)
    Start-Sleep -Milliseconds 650
    $r=[InteractionProbe+Rect]::new(); [void][InteractionProbe]::GetWindowRect($main,[ref]$r)
    $s=[InteractionProbe]::GetDpiForWindow($main)/96.0
    $count=[InteractionProbe]::GetProp($main,'WinDock.ItemCount').ToInt64()
    $pinCount=@(Pins).Count
    $dividers=@()
    if ($count -gt $pinCount -and $pinCount -gt 1) { $dividers += $pinCount-1 }
    if ($count -gt 1) { $dividers += $count-1 }
    $base=$count*54+($count-1)*10+26+$dividers.Count*15
    $before=@($dividers | Where-Object { $_ -le $index }).Count
    $x=[int]([Math]::Round((($r.Right-$r.Left)/$s-$base)/2+13+27+$index*64+$before*15)*$s)
    $y=[int]([Math]::Round(($r.Bottom-$r.Top)/$s-22-27)*$s)
    return @($x,$y)
}
function Mouse([uint32]$message,[int]$x,[int]$y) {
    [void](Send $main $message 1 (($x -band 0xffff) -bor (($y -band 0xffff) -shl 16)))
}
function Select-Pin($panel,[int]$index) {
    $list=[InteractionProbe]::GetDlgItem($panel,270)
    [void](Send $list 0x186 $index)
    [void](Send $panel 0x111 (270 -bor (1 -shl 16)) $list.ToInt64())
}
function Open-ItemMenu([int]$index,[string]$name) {
    $point=Position $index
    $bounds=[InteractionProbe+Rect]::new(); [void][InteractionProbe]::GetWindowRect($main,[ref]$bounds)
    $x=$bounds.Left+$point[0]; $y=$bounds.Top+$point[1]
    $script:menuActivationAllowed=[InteractionProbe]::SetForegroundWindow($main)
    [void][InteractionProbe]::PostMessage($main,0x7b,[IntPtr]::Zero,[IntPtr](($x -band 0xffff) -bor (($y -band 0xffff) -shl 16)))
    $popup=[IntPtr]::Zero
    foreach($attempt in 1..40) {
        Start-Sleep -Milliseconds 50
        $popup=[InteractionProbe]::Find($process.Id,'#32768')
        if($popup -ne [IntPtr]::Zero) { break }
    }
    Assert ($popup -ne [IntPtr]::Zero) "Item context menu $name did not open."
    Assert ([InteractionProbe]::GetProp($popup,'WinDock.GlassBackdrop') -eq [IntPtr]::Zero) 'The item context menu must be opaque.'
    $menu=Send $popup 0x1e1
    $commands=@(); $labels=@(); $rows=@{}
    for($row=0;$row -lt [InteractionProbe]::GetMenuItemCount($menu);$row++) {
        $label=[Text.StringBuilder]::new(256)
        [void][InteractionProbe]::GetMenuString($menu,$row,$label,$label.Capacity,0x400)
        if($label.Length) {
            $id=[InteractionProbe]::GetMenuItemID($menu,$row)
            $commands += $id; $labels += $label.ToString(); $rows[[int]$id]=$row
        }
    }
    Assert ($commands -notcontains 1 -and $commands -notcontains 5 -and $commands -notcontains 6 -and $commands -notcontains 7 -and $commands -notcontains 8 -and $commands -notcontains 14) 'Item menus still contain unrelated global commands.'
    Add-Type -AssemblyName System.Drawing
    $rectangle=[InteractionProbe+Rect]::new(); [void][InteractionProbe]::GetWindowRect($popup,[ref]$rectangle)
    $width=($rectangle.Right-$rectangle.Left)*96.0/[InteractionProbe]::GetDpiForWindow($popup)
    Assert ($width -lt 255) 'The item context menu is too wide.'
    $image=[Drawing.Bitmap]::new($rectangle.Right-$rectangle.Left,$rectangle.Bottom-$rectangle.Top)
    $graphics=[Drawing.Graphics]::FromImage($image); $dc=$graphics.GetHdc()
    try { Assert ([InteractionProbe]::PrintWindow($popup,$dc,2)) 'Could not capture the item menu.' }
    finally { $graphics.ReleaseHdc($dc); $graphics.Dispose() }
    try {
        $output=[IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report)); [void][IO.Directory]::CreateDirectory($output)
        $image.Save((Join-Path $output "item-menu-$name.png"),[Drawing.Imaging.ImageFormat]::Png)
    } finally { $image.Dispose() }
    return [pscustomobject]@{Window=$popup;Menu=$menu;Commands=$commands;Labels=$labels;Rows=$rows}
}
function Finish-ItemMenu($menu,[int]$command=0) {
    if($command) {
        Assert ($menu.Rows.ContainsKey($command)) 'Requested item command was not present.'
        $row=$menu.Rows[$command]
        $bounds=[InteractionProbe+Rect]::new()
        Assert ([InteractionProbe]::GetMenuItemRect($menu.Window,$menu.Menu,$row,[ref]$bounds)) 'Cannot resolve menu item screen bounds.'
        Assert ([InteractionProbe]::SetCursorPos([int](($bounds.Left+$bounds.Right)/2),[int](($bounds.Top+$bounds.Bottom)/2))) 'Cannot position pointer over menu item.'
        Wait-DockTestState {
            $state=[InteractionProbe]::GetMenuState($menu.Menu,$row,0x400)
            $state -ne [uint32]::MaxValue -and ($state -band 0x80) -ne 0
        } "Menu command $command was not highlighted."
        $pointer=[InteractionProbe+Point]::new()
        Assert ([InteractionProbe]::GetCursorPos([ref]$pointer) -and [InteractionProbe]::WindowFromPoint($pointer) -eq $menu.Window -and
            $pointer.X -ge $bounds.Left -and $pointer.X -lt $bounds.Right -and $pointer.Y -ge $bounds.Top -and $pointer.Y -lt $bounds.Bottom) `
            "Pointer left menu command $command before selection."
        [InteractionProbe]::mouse_event(2,0,0,0,[UIntPtr]::Zero)
        [InteractionProbe]::mouse_event(4,0,0,0,[UIntPtr]::Zero)
    } else {
        [void][InteractionProbe]::PostMessage($main,0x1f,[IntPtr]::Zero,[IntPtr]::Zero)
    }
    Wait-DockTestState { [InteractionProbe]::Find($process.Id,'#32768') -eq [IntPtr]::Zero } "Item menu did not close for command $command."
    [void](Send $main 0)
    $actual=[InteractionProbe]::GetProp($main,'WinDock.TestMenuCommand').ToInt64()-1
    Write-Host "Item menu command: expected=$command actual=$actual"
    Assert ($actual -eq $command) "Menu returned command $actual instead of $command."
    [void][InteractionProbe]::SetCursorPos($parkedCursor.X,$parkedCursor.Y)
}
$profile=New-DockTestProfile $exe $Report
$config=Join-Path $profile 'prototype.ini'; $pinsFile=Join-Path $profile 'pins.ini'
$oldForeground=[InteractionProbe]::GetForegroundWindow()
$process=$null; $fixture=[IntPtr]::Zero; $fullscreenProcess=$null; $checks=0
$appFixture=$null; $appFixtureWindow=[IntPtr]::Zero
$previousDpi=[InteractionProbe]::SetThreadDpiAwarenessContext([IntPtr]::new(-4))
$savedCursor=[InteractionProbe+Point]::new(); [void][InteractionProbe]::GetCursorPos([ref]$savedCursor)
$parkedCursor=[InteractionProbe+Point]::new(); $parkedCursor.X=64; $parkedCursor.Y=64
try {
    [void][InteractionProbe]::SetCursorPos($parkedCursor.X,$parkedCursor.Y)
    [IO.File]::WriteAllText($config,"[Dock]`r`nIconSize=54`r`nAutoHide=0`r`nLanguage=0`r`nShowSettingsItem=1`r`nShowDesktopItem=0`r`nAvoidFullscreen=1`r`n",[Text.Encoding]::Unicode)
    $cmd=Join-Path $env:SystemRoot 'System32\cmd.exe'; $editor=Join-Path $env:SystemRoot 'System32\notepad.exe'
    [IO.File]::WriteAllText($pinsFile,"[Pins]`r`nVersion=1`r`nCount=2`r`n[Item0]`r`nLabel=Command Prompt`r`nTarget=$cmd`r`nExecutable=$cmd`r`nIcon=$cmd`r`n[Item1]`r`nLabel=Notepad`r`nTarget=$editor`r`nExecutable=$editor`r`nIcon=$editor`r`n",[Text.Encoding]::Unicode)
    $fixtureExe=Join-Path $root "out\build\$Preset\dock_application_tests.exe"
    $fixtureFolder=Join-Path $profile 'fixture'
    [void][IO.Directory]::CreateDirectory($fixtureFolder)
    $appFixture=Start-Process -FilePath $fixtureExe -ArgumentList @('--drag-fixture','windock-drag-fixture') -WorkingDirectory $fixtureFolder -PassThru -WindowStyle Hidden
    foreach ($attempt in 1..40) {
        Start-Sleep -Milliseconds 50
        $appFixtureWindow=[InteractionProbe]::Find($appFixture.Id,'WinDock.TestFixture','windock-drag-fixture')
        if ($appFixtureWindow -ne [IntPtr]::Zero) { break }
    }
    Assert ($appFixtureWindow -ne [IntPtr]::Zero) 'Running-app fixture did not start.'
    [void][InteractionProbe]::SetWindowPos($appFixtureWindow,[IntPtr]::new(-1),0,0,0,0,0x53)
    Assert ([InteractionProbe]::IsWindowVisible($appFixtureWindow)) 'The running-app fixture must be visible for Dock enumeration.'
    $process=Start-DockTestProcess $exe $profile
    Start-Sleep -Seconds 2
    $main=[InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype')
    Assert ($main -ne [IntPtr]::Zero) 'Dock did not start.'
    $before=@(Pins); Assert ($before[1] -eq $cmd -and $before[2] -eq $editor) 'Unexpected initial pin order.'
    $menu=Open-ItemMenu 0 'system'
    Assert (($menu.Commands -join ',') -eq '9,12') 'System shortcuts must only expose Open and Settings.'
    Finish-ItemMenu $menu
    $menu=Open-ItemMenu ([int][InteractionProbe]::GetProp($main,'WinDock.ItemCount').ToInt64()-1) 'recycle'
    Assert (($menu.Commands -join ',') -eq '9,15,12') 'Recycle Bin actions or protected-pin behavior changed.'
    Finish-ItemMenu $menu
    $a=Position 1; $b=Position 2
    Mouse 0x201 $a[0] $a[1]; Mouse 0x200 $b[0] $b[1]; Mouse 0x202 $b[0] $b[1]
    $after=@(Pins); Assert ($after[1] -eq $editor -and $after[2] -eq $cmd) "Drag did not persist the new pin order. Count=$([InteractionProbe]::GetProp($main,'WinDock.ItemCount')) A=$a B=$b Targets=$($after -join ';')"
    $a=Position 1; $b=Position 2
    Mouse 0x201 $a[0] $a[1]; Mouse 0x200 $b[0] $b[1]
    [void](Send $main 0x1f)
    Assert ((@(Pins) -join '|') -eq ($after -join '|')) 'Cancel did not restore the pin order.'
    $a=Position 1
    Mouse 0x201 $a[0] $a[1]; Mouse 0x200 $a[0] 0; Mouse 0x202 $a[0] 0
    $remaining=@(Pins)
    Assert ($remaining -notcontains $editor -and $remaining -contains $cmd) 'Drag out did not unpin just the selected item.'
    Assert (Test-Path -LiteralPath $editor) 'Unpin removed the actual file.'
    $menu=Open-ItemMenu 2 'running'
    Assert (($menu.Commands -join ',') -eq '9,10,11,13,12') 'Running apps must expose only application actions and Settings.'
    Assert ($menu.Labels -contains 'Keep in Dock') 'An unpinned running app does not offer Keep in Dock.'
    Finish-ItemMenu $menu 11
    Assert ((@(Pins))[2] -eq $fixtureExe -and !$appFixture.HasExited) "Pinning from the menu did not persist the application: $(@(Pins) -join '|'); exited=$($appFixture.HasExited)."
    $menu=Open-ItemMenu 2 'pinned'
    Assert ($menu.Labels -contains 'Remove from Dock') 'Pinned app does not offer Remove from Dock.'
    Finish-ItemMenu $menu 11
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|') -and !$appFixture.HasExited) 'Unpinning from the menu did not preserve the running application.'
    $menu=Open-ItemMenu 2 'switch'
    Finish-ItemMenu $menu 9
    Start-Sleep -Milliseconds 200
    $switchResult='not exercised: Windows denied Dock foreground activation for synthetic input'
    if([InteractionProbe]::GetForegroundWindow() -eq $appFixtureWindow) { $switchResult='fixture activated via menu' }
    else { Assert (!$menuActivationAllowed) 'The app menu Open / switch command did not activate its window despite foreground access.' }
    $system=Position 0
    Mouse 0x201 $system[0] $system[1]; Mouse 0x200 $system[0] 0; Mouse 0x202 $system[0] 0
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Dragging changed protected system pins.'
    $running=Position 2; $destination=Position 1
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 ($destination[0]-16) $destination[1]
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Running-app drag saved before release.'
    [void](Send $main 0x1f)
    Mouse 0x202 ($destination[0]-16) $destination[1]
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Canceling running-app drag changed pins.'
    $running=Position 2
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 $running[0] 0; Mouse 0x202 $running[0] 0
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Dropping a running app outside the Dock pinned it.'
    [void](Send $main 0x111 12)
    $panel=[InteractionProbe]::Find($process.Id,'WinDock.Settings'); Click $panel 200; Click $panel 255
    $list=[InteractionProbe]::GetDlgItem($panel,270)
    Assert ((Send $list 0x18b).ToInt64() -eq $remaining.Count) 'Pinned manager does not show the existing pins.'
    $running=Position 2; $destination=Position 1
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 ($destination[0]-16) $destination[1]; Mouse 0x202 ($destination[0]-16) $destination[1]
    $dragPinned=@(Pins)
    Assert ($dragPinned[1] -eq $fixtureExe -and $dragPinned[2] -eq $cmd) "Running app was not inserted at the requested position: $($dragPinned -join '|')"
    Assert (@($dragPinned | Where-Object { $_ -eq $fixtureExe }).Count -eq 1) 'Dragging a running app created duplicate pins.'
    Assert ((Send $list 0x18b).ToInt64() -eq $dragPinned.Count) 'The open manager did not refresh after dragging an app into the fixed section.'
    Select-Pin $panel 1; Click $panel 272
    Assert ((@(Pins))[2] -eq $fixtureExe) 'Move down did not persist the selected pin.'
    Assert ((Send $list 0x188).ToInt64() -eq 2) 'Selection did not follow the moved pin.'
    Click $panel 271
    Assert ((@(Pins))[1] -eq $fixtureExe) 'Move up did not persist the selected pin.'
    Select-Pin $panel 0
    Assert (![InteractionProbe]::IsWindowEnabled([InteractionProbe]::GetDlgItem($panel,273))) 'System pin removal is enabled.'
    [void](Send $panel 0x111 273)
    Assert ((@(Pins) -join '|') -eq ($dragPinned -join '|')) 'The manager removed a protected system pin.'
    Select-Pin $panel ($dragPinned.Count-1)
    Assert (![InteractionProbe]::IsWindowEnabled([InteractionProbe]::GetDlgItem($panel,271))) 'Recycle Bin can be reordered.'
    [void](Send $panel 0x10)
    [void][InteractionProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($process.WaitForExit(5000)) 'Dock did not close for the persistence test.'
    $process=Start-DockTestProcess $exe $profile
    Start-Sleep -Seconds 2
    $main=[InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype')
    Assert ((@(Pins) -join '|') -eq ($dragPinned -join '|')) 'Dragged pin or manager order was lost after restarting.'
    [void](Send $main 0x111 12)
    $panel=[InteractionProbe]::Find($process.Id,'WinDock.Settings'); Click $panel 200; Click $panel 255
    $list=[InteractionProbe]::GetDlgItem($panel,270)
    Select-Pin $panel 1; Click $panel 273
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Unpin did not remove just the selected shortcut.'
    Assert (!$appFixture.HasExited -and (Test-Path -LiteralPath $fixtureExe)) 'Unpin closed the running app or deleted its executable.'
    Assert ((Send $list 0x18b).ToInt64() -eq $remaining.Count) 'The manager list did not refresh after unpinning.'
    $running=Position 2; $destination=Position 1
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 ($destination[0]-16) $destination[1]
    [void](Send $main 0x100 27)
    Mouse 0x202 ($destination[0]-16) $destination[1]
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Escape did not cancel running-app pinning.'
    $running=Position 2; $destination=Position 1
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 ($destination[0]-16) $destination[1]
    Mouse 0x200 $running[0] $running[1]; Mouse 0x202 $running[0] $running[1]
    Assert ((@(Pins) -join '|') -eq ($remaining -join '|')) 'Returning to the running section still pinned the app.'
    Select-Pin $panel 1; Click $panel 273
    $onlySystem=@(Pins)
    Assert ($onlySystem.Count -eq 2) 'The last user pin could not be removed in the manager.'
    $running=Position 1; $destination=Position 0
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 $destination[0] $destination[1]; Mouse 0x202 $destination[0] $destination[1]
    Assert ((@(Pins))[1] -eq $fixtureExe) 'A running app cannot become the first user pin.'
    Assert ((Send $list 0x18b).ToInt64() -eq 3) 'The manager did not synchronize the first user pin.'
    Select-Pin $panel 1; Click $panel 273
    [void](Send $panel 0x10)
    [void](Send $main 0x111 12)
    $panel=[InteractionProbe]::Find($process.Id,'WinDock.Settings'); Click $panel 200; Click $panel 256; Click $panel 248
    $running=Position 0
    $targetX=$running[0]-36
    Mouse 0x201 $running[0] $running[1]; Mouse 0x200 $targetX $running[1]; Mouse 0x202 $targetX $running[1]
    Assert ((@(Pins))[0] -eq $fixtureExe) 'A running app cannot create a fixed section with all system shortcuts hidden.'
    Click $panel 257; Click $panel 255; Select-Pin $panel 0; Click $panel 273
    Assert (@(Pins).Count -eq 1) 'The manager cannot return to a Dock containing only Recycle Bin.'
    Click $panel 200; Click $panel 256; Click $panel 248
    [void](Send $panel 0x10)
    [void](Send $main 0x111 12)
    $panel=[InteractionProbe]::Find($process.Id,'WinDock.Settings'); Assert ($panel -ne [IntPtr]::Zero) 'Settings did not open.'; Click $panel 205
    foreach ($id in 260..262) {
        Assert ([InteractionProbe]::GetDlgItem($panel,$id) -eq [IntPtr]::Zero) "Removed folder control $id is still present."
    }
    Assert ([InteractionProbe]::IsWindowVisible([InteractionProbe]::GetDlgItem($panel,264))) 'Display selection is missing from Behavior.'
    Click $panel 200
    Assert ([InteractionProbe]::GetDlgItem($panel,249) -eq [IntPtr]::Zero) 'The removed Downloads toggle is still present.'
    [void](Send $panel 0x10)
    $menu=Open-ItemMenu 1 'close'
    Assert ($menu.Labels -contains 'Close app windows') 'The close command should not imply process termination.'
    Finish-ItemMenu $menu 13
    Assert ($appFixture.WaitForExit(5000)) 'Close app windows did not request a normal close of the isolated fixture.'
    $m=[InteractionProbe+Monitor]::new(); $m.Size=[Runtime.InteropServices.Marshal]::SizeOf($m)
    $monitor=[InteractionProbe]::MonitorFromWindow($main,2)
    Assert ([InteractionProbe]::GetMonitorInfo($monitor,[ref]$m)) 'Cannot read the Dock monitor bounds.'
    $fullscreenProcess=Start-Process -FilePath $fixtureExe -ArgumentList @('--fullscreen-fixture','windock-fullscreen-fixture',"$($m.Bounds.Left)","$($m.Bounds.Top)","$($m.Bounds.Right)","$($m.Bounds.Bottom)") -WorkingDirectory $fixtureFolder -PassThru -WindowStyle Hidden
    Wait-DockTestState { [InteractionProbe]::Find($fullscreenProcess.Id,'WinDock.TestFixture','windock-fullscreen-fixture') -ne [IntPtr]::Zero } 'Fullscreen fixture could not be created.'
    $fixture=[InteractionProbe]::Find($fullscreenProcess.Id,'WinDock.TestFixture','windock-fullscreen-fixture')
    $fixtureBounds=[InteractionProbe+Rect]::new()
    Assert ([InteractionProbe]::GetWindowRect($fixture,[ref]$fixtureBounds) -and
        $fixtureBounds.Left -le $m.Bounds.Left -and $fixtureBounds.Top -le $m.Bounds.Top -and
        $fixtureBounds.Right -ge $m.Bounds.Right -and $fixtureBounds.Bottom -ge $m.Bounds.Bottom) `
        "Fullscreen fixture does not cover the Dock monitor: $($fixtureBounds.Left),$($fixtureBounds.Top),$($fixtureBounds.Right),$($fixtureBounds.Bottom)."
    [void][InteractionProbe]::SetCursorPos([int](($m.Bounds.Left+$m.Bounds.Right)/2),[int](($m.Bounds.Top+$m.Bounds.Bottom)/2))
    [InteractionProbe]::mouse_event(2,0,0,0,[UIntPtr]::Zero)
    [InteractionProbe]::mouse_event(4,0,0,0,[UIntPtr]::Zero)
    Wait-DockTestState { [InteractionProbe]::GetForegroundWindow() -eq $fixture } 'Fullscreen fixture did not receive focus.'
    Write-Host "Fullscreen fixture=$fixture target=$monitor fixture_monitor=$([InteractionProbe]::MonitorFromWindow($fixture,2)) style=$([InteractionProbe]::GetWindowLongPtr($fixture,-16).ToInt64()) foreground=$([InteractionProbe]::GetForegroundWindow()) avoid=$([InteractionProbe]::GetPrivateProfileInt('Dock','AvoidFullscreen',0,$config))"
    try {
        Wait-DockTestState { [InteractionProbe]::GetProp($main,'WinDock.FullscreenHidden') -ne [IntPtr]::Zero } 'Dock did not avoid the activated fullscreen fixture.'
    } catch {
        Write-Host "Foreground at timeout=$([InteractionProbe]::GetForegroundWindow()); Dock monitor=$([InteractionProbe]::MonitorFromWindow($main,2)); Dock visible=$([InteractionProbe]::IsWindowVisible($main)); fixture visible=$([InteractionProbe]::IsWindowVisible($fixture))"
        throw
    }
    Assert (![InteractionProbe]::IsWindowVisible($main)) 'The Dock is visible over the fullscreen fixture.'
    [void][InteractionProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($process.WaitForExit(5000)) 'Dock did not close for the fullscreen startup test.'
    $process=Start-DockTestProcess $exe $profile
    Wait-DockTestState { [InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype') -ne [IntPtr]::Zero } 'Dock did not restart in fullscreen.'
    $main=[InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype')
    Wait-DockTestState { [InteractionProbe]::GetProp($main,'WinDock.FullscreenHidden') -ne [IntPtr]::Zero } 'Dock did not detect fullscreen on startup.'
    [void](Send $main 0)
    Assert ([InteractionProbe]::GetForegroundWindow() -eq $fixture -and ![InteractionProbe]::IsWindowVisible($main)) 'Dock appeared over fullscreen on startup.'
    $fullscreenResult = 'activated borderless fixture and restart in fullscreen passed'
    [void][InteractionProbe]::PostMessage($fixture,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($fullscreenProcess.WaitForExit(5000)) 'Fullscreen fixture did not exit.'
    $fixture=[IntPtr]::Zero
    Wait-DockTestState { [InteractionProbe]::GetProp($main,'WinDock.FullscreenHidden') -eq [IntPtr]::Zero -and [InteractionProbe]::IsWindowVisible($main) } 'Dock did not recover after fullscreen exit.'
    [void][InteractionProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($process.WaitForExit(5000)) 'Dock did not close for legacy migration testing.'
    $downloadsKey = Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders'
    $downloads = [Environment]::ExpandEnvironmentVariables($downloadsKey.'{374DE290-123F-4565-9164-39C4925E467B}')
    Assert (![string]::IsNullOrEmpty($downloads) -and (Test-Path -LiteralPath $downloads -PathType Container)) 'Downloads fixture directory is unavailable.'
    $explorer = Join-Path $env:SystemRoot 'explorer.exe'
    $customFolder = Join-Path $root 'tests'
    [IO.File]::WriteAllText($config,"[Dock]`r`nIconSize=54`r`nAutoHide=0`r`nLanguage=0`r`nShowSettingsItem=1`r`nShowDesktopItem=0`r`nShowDownloadsItem=1`r`nFolderPath=$customFolder`r`n",[Text.Encoding]::Unicode)
    [IO.File]::WriteAllText($pinsFile,"[Pins]`r`nVersion=1`r`nCount=4`r`n[Item0]`r`nLabel=Command Prompt`r`nTarget=$cmd`r`nExecutable=$cmd`r`nIcon=$cmd`r`n[Item1]`r`nLabel=Downloads`r`nTarget=$downloads`r`nDestination=1`r`nAction=FolderShortcut`r`n[Item2]`r`nLabel=Custom folder`r`nTarget=$customFolder`r`nDestination=1`r`nAction=FolderShortcut`r`n[Item3]`r`nLabel=File Explorer`r`nTarget=$explorer`r`nExecutable=$explorer`r`nIcon=$explorer`r`n",[Text.Encoding]::Unicode)
    $process=Start-DockTestProcess $exe $profile
    Start-Sleep -Seconds 2
    $main=[InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype')
    Assert ($main -ne [IntPtr]::Zero) 'Dock did not start with the legacy profile.'
    $migrated=@(Pins)
    Assert ($migrated.Count -eq 5 -and $migrated[1] -eq $cmd -and $migrated[2] -eq $customFolder -and $migrated[3] -eq $explorer) 'Migration changed ordinary pins or removed File Explorer.'
    Assert ($migrated -notcontains $downloads) 'Legacy Downloads shortcut was not removed.'
    Assert ([InteractionProbe]::GetPrivateProfileInt('Pins','FolderShortcutMigrated',0,$pinsFile) -eq 1) 'Migration was not recorded.'
    Assert ([InteractionProbe]::Read($config,'Dock','ShowDownloadsItem') -eq '' -and [InteractionProbe]::Read($config,'Dock','FolderPath') -eq '') 'Obsolete folder settings were not removed.'
    Assert ([InteractionProbe]::Read($pinsFile,'Item2','Action') -eq '') 'Custom folder still has the legacy protected action.'
    [void][InteractionProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($process.WaitForExit(5000)) 'Dock did not close after migrating.'
    $process=Start-DockTestProcess $exe $profile
    Start-Sleep -Seconds 2
    $main=[InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype')
    Assert ($main -ne [IntPtr]::Zero -and ((@(Pins) -join '|') -eq ($migrated -join '|'))) 'Restart recreated Downloads or changed preserved pins.'
    [void](Send $main 0x111 12)
    $panel=[InteractionProbe]::Find($process.Id,'WinDock.Settings'); Click $panel 200; Click $panel 255
    Select-Pin $panel 2
    Assert ([InteractionProbe]::IsWindowEnabled([InteractionProbe]::GetDlgItem($panel,273))) 'Migrated custom folder cannot be managed as an ordinary pin.'
    Click $panel 273
    Assert ((@(Pins)) -notcontains $customFolder -and (Test-Path -LiteralPath $customFolder -PathType Container)) 'Unpinning a custom folder changed its files.'
    Assert ((@(Pins)) -contains $explorer) 'Unpinning a custom folder removed File Explorer.'
    [void](Send $panel 0x10)
    $result=[ordered]@{passed=$true;checks=$checks;item_menus='system and recycle commands; application scope, pin/unpin and graceful close via native menu selection';application_switch=$switchResult;drag_input='native window messages';running_to_pinned='insert, cancel, invalid drop, no duplicates, restart persistence';pinned_manager='live sync, move up/down, unpin without close, protected system items';fullscreen=$fullscreenResult;downloads_migration='removed across restart; Explorer and ordinary pins preserved; custom folders editable'}
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report)))
    $result | ConvertTo-Json | Set-Content -LiteralPath $Report -Encoding utf8
    $result
} finally {
    if ($fullscreenProcess -and !$fullscreenProcess.HasExited) {
        if ($fixture -ne [IntPtr]::Zero) { [void][InteractionProbe]::PostMessage($fixture,0x10,[IntPtr]::Zero,[IntPtr]::Zero) }
        if (!$fullscreenProcess.WaitForExit(3000)) { $fullscreenProcess.Kill(); $fullscreenProcess.WaitForExit() }
    }
    if ($process -and !$process.HasExited) {
        $main=[InteractionProbe]::Find($process.Id,'WinDock.VisualPrototype')
        [void][InteractionProbe]::PostMessage($main,0x1f,[IntPtr]::Zero,[IntPtr]::Zero)
        [void][InteractionProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
        if (!$process.WaitForExit(5000)) { throw "Interaction test instance did not close: $profile" }
    }
    [void][InteractionProbe]::SetCursorPos($savedCursor.X,$savedCursor.Y)
    if ($previousDpi -ne [IntPtr]::Zero) { [void][InteractionProbe]::SetThreadDpiAwarenessContext($previousDpi) }
    if ($appFixture -and !$appFixture.HasExited) {
        [void][InteractionProbe]::PostMessage($appFixtureWindow,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
        if (!$appFixture.WaitForExit(5000)) { Write-Warning 'The isolated running-app fixture did not close.' }
    }
    [void][InteractionProbe]::SetForegroundWindow($oldForeground)
}
