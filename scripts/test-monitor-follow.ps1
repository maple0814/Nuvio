param([string]$Report = '', [ValidateSet('release','debug')][string]$Preset = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\monitor-follow\monitors.json' }
$outputFolder = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report))
[void][IO.Directory]::CreateDirectory($outputFolder)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class MonitorProbe {
    public delegate bool EnumWindow(IntPtr window, IntPtr parameter);
    public delegate bool EnumMonitor(IntPtr monitor,IntPtr dc,IntPtr rect,IntPtr parameter);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X,Y; }
    [StructLayout(LayoutKind.Sequential)] public struct GuiThreadInfo {
        public uint Size, Flags;
        public IntPtr Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public Rect CaretBounds;
    }
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] public struct MonitorInfo {
        public int Size; public Rect Bounds,Work; public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string Device;
    }
    public sealed class Display { public IntPtr Handle; public MonitorInfo Info; }
    [StructLayout(LayoutKind.Sequential)] struct MouseInput { public int X,Y; public uint Data,Flags,Time; public UIntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public MouseInput Mouse; }
    [DllImport("user32.dll")] static extern bool EnumDisplayMonitors(IntPtr dc,IntPtr clip,EnumMonitor callback,IntPtr param);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindow callback,IntPtr parameter);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window,StringBuilder name,int count);
    public static IntPtr[] StatusBars(int process) {
        var windows=new List<IntPtr>();
        EnumWindows((window,parameter)=>{
            uint owner; GetWindowThreadProcessId(window,out owner);
            var name=new StringBuilder(128); GetClassName(window,name,name.Capacity);
            if(owner==process && name.ToString()=="WinDock.StatusBar") windows.Add(window);
            return true;
        },IntPtr.Zero);
        return windows.ToArray();
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool GetMonitorInfo(IntPtr monitor,ref MonitorInfo info);
    public static Display[] Displays() {
        var result=new List<Display>();
        EnumDisplayMonitors(IntPtr.Zero,IntPtr.Zero,(h,dc,r,p)=>{
            var info=new MonitorInfo {Size=Marshal.SizeOf(typeof(MonitorInfo))};
            if(!GetMonitorInfo(h,ref info)) throw new Exception("GetMonitorInfo failed");
            result.Add(new Display {Handle=h,Info=info}); return true;
        },IntPtr.Zero); return result.ToArray();
    }
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll")] static extern uint SendInput(uint count,Input[] input,int size);
    public static void Move(int x,int y) {
        int left=GetSystemMetrics(76),top=GetSystemMetrics(77),width=GetSystemMetrics(78),height=GetSystemMetrics(79);
        var item=new Input {Mouse=new MouseInput {
            X=(int)Math.Round((x-left+0.5)*65536.0/width),Y=(int)Math.Round((y-top+0.5)*65536.0/height),Flags=0xc001}};
        if(SendInput(1,new[]{item},Marshal.SizeOf(typeof(Input)))!=1) throw new Exception("SendInput mouse move failed");
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string title);
    public static IntPtr Find(string cls) { return FindWindow(cls,null); }
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h,out uint process);
    [DllImport("user32.dll")] public static extern bool GetGUIThreadInfo(uint thread,ref GuiThreadInfo info);
    public static IntPtr CapturedWindow(IntPtr window) {
        uint process;
        uint thread=GetWindowThreadProcessId(window,out process);
        var info=new GuiThreadInfo {Size=(uint)Marshal.SizeOf(typeof(GuiThreadInfo))};
        if(!GetGUIThreadInfo(thread,ref info)) throw new Exception("Could not query Dock mouse capture.");
        return info.Capture;
    }
    public static bool OwnedBy(IntPtr h,int process) { uint owner; GetWindowThreadProcessId(h,out owner); return owner==process; }
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window,int id);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out Rect rect);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr h,uint flags);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromPoint(Point point,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr h,string name);
    [DllImport("user32.dll")] public static extern bool GetPhysicalCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags,uint x,uint y,uint data,UIntPtr extra);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process,uint flags);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr CreateWindowEx(uint ex,string cls,string title,uint style,int x,int y,int w,int height,IntPtr owner,IntPtr menu,IntPtr instance,IntPtr param);
    [DllImport("user32.dll")] public static extern bool DestroyWindow(IntPtr h);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section,string key,int fallback,string path);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileString(string section,string key,string value,string path);
    public static int ContentPixels(byte[] bytes,int width,int height,int stride) {
        int count=0;
        for(int y=0;y<height-6;y++) for(int x=0;x<width;x++) {
            int p=y*stride+x*4; if(bytes[p]>12||bytes[p+1]>12||bytes[p+2]>12) count++;
        }
        return count;
    }
}
'@
function Send($window,[uint32]$message,[long]$wparam=0,[long]$lparam=0) { [MonitorProbe]::SendMessage($window,$message,[IntPtr]$wparam,[IntPtr]$lparam) }
function Assert($condition,[string]$message) { if (!$condition) { throw $message }; $script:checks++ }
function Click([int]$id) { [void](Send ([MonitorProbe]::GetDlgItem($script:panel,$id)) 0xf5) }
function Find-Window([string]$name) {
    foreach ($attempt in 1..50) {
        $h=[MonitorProbe]::Find($name)
        if ($h -ne [IntPtr]::Zero -and [MonitorProbe]::OwnedBy($h,$script:process.Id)) { return $h }
        Start-Sleep -Milliseconds 50
    }
    throw "Missing window $name."
}
function Start-Dock {
    $script:process=Start-DockTestProcess $exe $profile
    $script:main=Find-Window 'WinDock.VisualPrototype'
    Start-Sleep -Milliseconds 500
}
function Stop-Dock {
    [void][MonitorProbe]::PostMessage($script:main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($script:process.WaitForExit(5000)) 'Display test instance did not close normally.'
    $script:panel=[IntPtr]::Zero
}
function Open-Behavior {
    [void](Send $script:main 0x111 12)
    $script:panel=Find-Window 'WinDock.Settings'
    Click 205
}
function Close-Panel { [void](Send $script:panel 0x10); $script:panel=[IntPtr]::Zero }
function Move-Interior($display) {
    Move-Pointer $display ([int](($display.Info.Work.Top+$display.Info.Work.Bottom)/2))
}
function Move-Edge($display,[switch]$Physical) {
    $bottom=if($Physical){$display.Info.Bounds.Bottom}else{$display.Info.Work.Bottom}
    Move-Pointer $display ($bottom-1)
}
function Move-Pointer($display,[int]$y) {
    $x=[int](($display.Info.Work.Left+$display.Info.Work.Right)/2)
    $script:rawBefore=[MonitorProbe]::GetProp($main,'WinDock.TestRawMouseCount').ToInt64()
    [MonitorProbe]::Move($x,$y)
    $point=[MonitorProbe+Point]::new()
    [void][MonitorProbe]::GetPhysicalCursorPos([ref]$point)
    Assert (([MonitorProbe]::MonitorFromPoint($point,0) -eq $display.Handle) -and $point.Y -eq $y) `
        "Input did not reach $($display.Info.Device): requested $x,$y; physical cursor $($point.X),$($point.Y)."
}
function Assert-Display($display,[string]$stage,[switch]$WaitForMove) {
    $r=[MonitorProbe+Rect]::new()
    if ($WaitForMove) {
        $clock=[Diagnostics.Stopwatch]::StartNew()
        do {
            [void][MonitorProbe]::GetWindowRect($script:main,[ref]$r)
            if ([MonitorProbe]::MonitorFromWindow($script:main,2) -eq $display.Handle -and
                $r.Bottom -eq $display.Info.Work.Bottom -and
                [Math]::Abs(($r.Left+$r.Right)-($display.Info.Work.Left+$display.Info.Work.Right)) -le 1) { break }
            Start-Sleep -Milliseconds 20
        } while ($clock.ElapsedMilliseconds -lt 2500)
    }
    if ([MonitorProbe]::MonitorFromWindow($script:main,2) -ne $display.Handle) {
        $actual=[MonitorProbe+Point]::new(); [void][MonitorProbe]::GetCursorPos([ref]$actual)
        $rawAfter=[MonitorProbe]::GetProp($main,'WinDock.TestRawMouseCount').ToInt64()
        $state=[MonitorProbe]::GetProp($main,'WinDock.TestMonitorEdge').ToInt32()
        $reason=@('not checked','mouse capture/button/menu','pointer outside edge','fullscreen window','waiting for dwell','dwell completed')[$state]
        $foregroundWindow=[MonitorProbe]::GetForegroundWindow()
        $foregroundBounds=[MonitorProbe+Rect]::new(); [void][MonitorProbe]::GetWindowRect($foregroundWindow,[ref]$foregroundBounds)
        Write-Host "Failure target=$($display.Info.Device) pointer=$($actual.X),$($actual.Y) raw_mouse=$rawBefore->$rawAfter edge=$reason foreground=$foregroundWindow bounds=$($foregroundBounds.Left),$($foregroundBounds.Top),$($foregroundBounds.Right),$($foregroundBounds.Bottom)"
    }
    Assert ([MonitorProbe]::MonitorFromWindow($script:main,2) -eq $display.Handle) "${stage}: Dock is on the wrong display."
    [void][MonitorProbe]::GetWindowRect($script:main,[ref]$r)
    Assert ($r.Bottom -eq $display.Info.Work.Bottom) "${stage}: Dock is not bottom-aligned to the destination work area."
    Assert ([Math]::Abs(($r.Left+$r.Right)-($display.Info.Work.Left+$display.Info.Work.Right)) -le 1) "${stage}: Dock is not centered."
    $script:observedDpi[$display.Info.Device]=[MonitorProbe]::GetDpiForWindow($script:main)
    $bars=@([MonitorProbe]::StatusBars($script:process.Id))
    Assert ($bars.Count -eq $displays.Count) "${stage}: status bar count does not match the display count."
    foreach ($screen in $displays) {
        $matching=@($bars | Where-Object { [MonitorProbe]::MonitorFromWindow($_,2) -eq $screen.Handle })
        Assert ($matching.Count -eq 1) "${stage}: a display lost its status bar while Dock moved."
        $bounds=[MonitorProbe+Rect]::new(); [void][MonitorProbe]::GetWindowRect($matching[0],[ref]$bounds)
        Assert ($bounds.Left -eq $screen.Info.Bounds.Left -and $bounds.Right -eq $screen.Info.Bounds.Right -and
            $bounds.Top -eq $screen.Info.Bounds.Top) "${stage}: a status bar moved off its display."
    }
}
function Capture([string]$name,$window=$script:main) {
    $r=[MonitorProbe+Rect]::new(); [void][MonitorProbe]::GetWindowRect($window,[ref]$r)
    $image=[Drawing.Bitmap]::new($r.Right-$r.Left,$r.Bottom-$r.Top,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics=[Drawing.Graphics]::FromImage($image)
    try {
        $dc=$graphics.GetHdc()
        try { Assert ([MonitorProbe]::PrintWindow($window,$dc,2)) 'Capture failed.' }
        finally { $graphics.ReleaseHdc($dc) }
        $image.Save((Join-Path $outputFolder "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
        $data=$image.LockBits([Drawing.Rectangle]::new(0,0,$image.Width,$image.Height),[Drawing.Imaging.ImageLockMode]::ReadOnly,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $bytes=[byte[]]::new($data.Stride*$image.Height)
            [Runtime.InteropServices.Marshal]::Copy($data.Scan0,$bytes,0,$bytes.Length)
            return [MonitorProbe]::ContentPixels($bytes,$image.Width,$image.Height,$data.Stride)
        } finally { $image.UnlockBits($data) }
    } finally { $graphics.Dispose(); $image.Dispose() }
}
function Dock-State {
    $state=(Send $main 0x8031).ToInt32()
    [pscustomobject]@{icons_ready=[bool]($state -band 1);animating=[bool]($state -band 2);mouse_active=[bool]($state -band 4);
        edge_held=[bool]($state -band 8);target_hidden=[bool]($state -band 16);hidden=[bool]($state -band 32)}
}
function Wait-Hidden([string]$stage) {
    Wait-DockTestState {
        $state = Dock-State
        # Migration starts from a hidden frame before animating the Dock back in.
        $state.hidden -and $state.target_hidden -and !$state.animating
    } "Dock did not finish hiding: $stage."
    Wait-DockTestState { (Capture $stage) -lt 300 } "Hidden Dock still drew content: $stage."
}
function Memory([string]$stage) {
    $script:process.Refresh()
    [pscustomobject]@{stage=$stage;working_set=$script:process.WorkingSet64;private_commit=$script:process.PrivateMemorySize64;
        gdi=[MonitorProbe]::GetGuiResources($script:process.Handle,0);user=[MonitorProbe]::GetGuiResources($script:process.Handle,1);
        handles=$script:process.HandleCount;dock=(Dock-State)}
}
function Measure-SettledResources([string]$stage) {
    Wait-Hidden $stage
    $steady=foreach ($sample in 1..5) {
        Wait-DockTestState {
            $state=Dock-State
            $state.hidden -and $state.target_hidden -and !$state.mouse_active -and !$state.edge_held -and !$state.animating -and $state.icons_ready
        } "Dock did not become idle: $stage."
        $reading=Memory "${stage}_$sample"
        $samples.Add($reading)
        $reading
        Start-Sleep -Milliseconds 100
    }
    [pscustomobject]@{gdi=($steady.gdi | Sort-Object)[2];user=($steady.user | Sort-Object)[2]}
}
$profile=New-DockTestProfile $exe $Report
$config=Join-Path $profile 'prototype.ini'
$previousDpi=[MonitorProbe]::SetThreadDpiAwarenessContext([IntPtr]::new(-4))
if ($previousDpi -eq [IntPtr]::Zero) { throw 'Could not enter per-monitor DPI awareness.' }
$cursor=[MonitorProbe+Point]::new(); [void][MonitorProbe]::GetCursorPos([ref]$cursor)
$foreground=[MonitorProbe]::GetForegroundWindow()
$checks=0; $process=$null; $main=[IntPtr]::Zero; $panel=[IntPtr]::Zero; $fixture=[IntPtr]::Zero; $focusFixture=[IntPtr]::Zero; $observedDpi=@{}
$samples=[Collections.Generic.List[object]]::new()
try {
    $displays=@([MonitorProbe]::Displays())
    Assert ($displays.Count -ge 2) 'Two physical displays are required; no multi-display pass is claimed.'
    $primary=@($displays | Where-Object { $_.Info.Flags -band 1 })[0]
    $other=@($displays | Where-Object { $_.Handle -ne $primary.Handle })[0]
    $anchorX=$primary.Info.Work.Left+100; $anchorY=$primary.Info.Work.Top+100
    $focusFixture=[MonitorProbe]::CreateWindowEx(8,'STATIC','WinDock display focus fixture',[uint32]2415919104,$anchorX,$anchorY,180,100,[IntPtr]::Zero,[IntPtr]::Zero,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($focusFixture -ne [IntPtr]::Zero) 'Could not create the non-fullscreen focus fixture.'
    [IO.File]::WriteAllText($config,"[Dock]`r`nLanguage=0`r`nAutoHide=0`r`nHideWindowsTaskbar=0`r`nAvoidFullscreen=1`r`nMonitor=$($primary.Info.Device)`r`n",[Text.Encoding]::Unicode)
    Move-Interior $primary
    Start-Dock; Open-Behavior
    Assert ((Send ([MonitorProbe]::GetDlgItem($panel,300)) 0xf0).ToInt64() -eq 1) 'Missing preference must default to enabled.'
    [void](Capture 'behavior-en' $panel)
    Click 201; Click 216; Click 205
    [void](Capture 'behavior-zh' $panel)
    Close-Panel
    [MonitorProbe]::Move(($anchorX+90),($anchorY+50))
    [MonitorProbe]::mouse_event(2,0,0,0,[UIntPtr]::Zero)
    [MonitorProbe]::mouse_event(4,0,0,0,[UIntPtr]::Zero)
    Wait-DockTestState { [MonitorProbe]::GetForegroundWindow() -eq $focusFixture } 'The non-fullscreen fixture did not receive focus.'
    $foregroundBefore=[MonitorProbe]::GetForegroundWindow()
    Move-Interior $other; Start-Sleep -Milliseconds 250
    Assert-Display $primary 'interior movement'
    Move-Edge $other
    Assert-Display $other 'secondary bottom edge' -WaitForMove
    Assert ([MonitorProbe]::GetForegroundWindow() -eq $foregroundBefore) 'Migration stole application focus.'
    Wait-DockTestState { (Capture 'secondary-visible') -gt 1000 } 'Dock did not reveal after moving to the secondary screen.'
    Move-Edge $primary -Physical
    Assert-Display $primary 'physical primary bottom' -WaitForMove
    Move-Edge $other; Start-Sleep -Milliseconds 35; Move-Interior $primary; Start-Sleep -Milliseconds 250
    Assert-Display $primary 'brief edge pass'
    Move-Edge $other
    Assert-Display $other 'second migration' -WaitForMove
    [void](Send $main 0x1a)
    Start-Sleep -Milliseconds 400
    Assert-Display $other 'application refresh'
    Open-Behavior; Click 300
    Assert ([MonitorProbe]::GetPrivateProfileInt('Dock','FollowMouseMonitor',-1,$config) -eq 0) 'Off preference was not saved.'
    Close-Panel
    Assert-Display $primary 'disable returns to configured display'
    Move-Edge $other; Start-Sleep -Milliseconds 350
    Assert-Display $primary 'disabled edge'
    Stop-Dock; Start-Dock; Open-Behavior
    Assert ((Send ([MonitorProbe]::GetDlgItem($panel,300)) 0xf0).ToInt64() -eq 0) 'Off preference did not survive restart.'
    Click 300
    Assert ([MonitorProbe]::GetPrivateProfileInt('Dock','FollowMouseMonitor',-1,$config) -eq 1) 'On preference was not saved.'
    Click 200; Click 213; Close-Panel
    Move-Interior $primary; Start-Sleep -Milliseconds 1600
    $hidden=Capture 'primary-hidden'
    Assert ($hidden -lt 300) "Auto-hide did not settle before reveal: $hidden colored pixels."
    Move-Edge $other; Start-Sleep -Milliseconds 550
    Assert-Display $other 'auto-hide migration'
    $revealed=Capture 'secondary-revealed'
    Assert ($revealed -gt 1000) 'Auto-hidden Dock did not reveal on the destination.'
    Start-Sleep -Milliseconds 1200
    Assert ((Capture 'secondary-edge-held') -gt 1000) 'Dock hid while the pointer was held at the bottom edge.'
    Open-Behavior; Click 300; Close-Panel
    Start-Sleep -Milliseconds 1600
    Assert-Display $primary 'disable while edge-held'
    Assert ((Capture 'disabled-auto-hidden') -lt 300) 'Disabling follow while edge-held left the Dock stuck open.'
    Open-Behavior; Click 300; Close-Panel
    Move-Interior $primary; Move-Edge $other
    Assert-Display $other 're-enable while auto-hidden' -WaitForMove
    Wait-DockTestState { (Capture 'secondary-reenabled') -gt 1000 } 'Dock did not reveal after re-enabling follow.'
    Move-Interior $other
    Wait-Hidden 'secondary-hidden'
    Move-Edge $other; Start-Sleep -Milliseconds 450
    $r=[MonitorProbe+Rect]::new(); [void][MonitorProbe]::GetWindowRect($main,[ref]$r)
    $packed=(([int](($r.Left+$r.Right)/2) -band 0xffff) -bor ((($r.Bottom-40) -band 0xffff) -shl 16))
    [void][MonitorProbe]::PostMessage($main,0x7b,[IntPtr]::Zero,[IntPtr]::new($packed))
    $popup=Find-Window '#32768'
    Move-Edge $primary; Start-Sleep -Milliseconds 350
    Assert-Display $other 'menu guard'
    [void][MonitorProbe]::PostMessage($main,0x1f,[IntPtr]::Zero,[IntPtr]::Zero)
    Wait-DockTestState { ![MonitorProbe]::IsWindowVisible($popup) } 'Dock menu did not close.'
    Move-Interior $primary; Move-Edge $primary; Start-Sleep -Milliseconds 450
    Assert-Display $primary 'menu dismissed'
    $r=[MonitorProbe+Rect]::new(); [void][MonitorProbe]::GetWindowRect($main,[ref]$r)
    $scale=[MonitorProbe]::GetDpiForWindow($main)/96.0
    $y=[int](($r.Bottom-$r.Top)-49*$scale)
    # Find a draggable icon since the row center can land in a gap or on a protected shortcut.
    for($x=0;$x -lt $r.Right-$r.Left;$x += [Math]::Max(1,[int](8*$scale))) {
        [void](Send $main 0x201 1 (($x -band 0xffff) -bor (($y -band 0xffff) -shl 16)))
        if([MonitorProbe]::CapturedWindow($main) -eq $main) { break }
    }
    Assert ([MonitorProbe]::CapturedWindow($main) -eq $main) 'The draggable Dock icon did not capture the mouse.'
    Move-Edge $other; Start-Sleep -Milliseconds 350
    Assert-Display $primary 'Dock capture guard'
    [void](Send $main 0x1f)
    Move-Interior $primary
    $b=$other.Info.Bounds
    $fixture=[MonitorProbe]::CreateWindowEx(0,'STATIC','WinDock display fullscreen fixture',[uint32]2415919104,$b.Left,$b.Top,$b.Right-$b.Left,$b.Bottom-$b.Top,[IntPtr]::Zero,[IntPtr]::Zero,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($fixture -ne [IntPtr]::Zero) 'Fullscreen fixture creation failed.'
    [void][MonitorProbe]::SetForegroundWindow($fixture)
    Wait-DockTestState { [MonitorProbe]::GetForegroundWindow() -eq $fixture } 'The fullscreen fixture did not receive focus.'
    Move-Edge $other
    Wait-DockTestState { [MonitorProbe]::GetProp($main,'WinDock.TestMonitorEdge').ToInt32() -eq 3 } 'Dock did not detect the fullscreen destination.'
    $fullscreenBar=@([MonitorProbe]::StatusBars($process.Id) | Where-Object { [MonitorProbe]::MonitorFromWindow($_,2) -eq $other.Handle })[0]
    $desktopBar=@([MonitorProbe]::StatusBars($process.Id) | Where-Object { [MonitorProbe]::MonitorFromWindow($_,2) -eq $primary.Handle })[0]
    Wait-DockTestState { ![MonitorProbe]::IsWindowVisible($fullscreenBar) } 'The fullscreen display status bar did not hide.'
    Assert ([MonitorProbe]::IsWindowVisible($desktopBar)) 'Fullscreen on another display hid the desktop status bar.'
    Assert-Display $primary 'fullscreen destination guard'
    $fullscreenResult='activated destination fixture passed'
    [void][MonitorProbe]::DestroyWindow($fixture); $fixture=[IntPtr]::Zero
    Wait-DockTestState { [MonitorProbe]::IsWindowVisible($fullscreenBar) } 'The status bar did not return after fullscreen exited.'
    Move-Interior $primary; Move-Edge $other
    Assert-Display $other 'fullscreen exited' -WaitForMove
    Move-Interior $other
    $beforeCycles=Measure-SettledResources 'before-cycles'
    foreach ($cycle in 1..12) {
        foreach ($destination in @($primary,$other)) {
            Move-Edge $destination
            Assert-Display $destination "cycle $cycle" -WaitForMove
        }
        $samples.Add((Memory "cycle_$cycle"))
    }
    Move-Interior $other
    $afterCycles=Measure-SettledResources 'after-cycles'
    Assert ($afterCycles.gdi -le $beforeCycles.gdi+2) "Steady GDI resources grew across migration cycles: $($beforeCycles.gdi) -> $($afterCycles.gdi)."
    Assert ($afterCycles.user -le $beforeCycles.user+2) "Steady USER resources grew across migration cycles: $($beforeCycles.user) -> $($afterCycles.user)."
    $process.Refresh(); $cpuBefore=$process.TotalProcessorTime.TotalSeconds
    Start-Sleep -Seconds 2
    $process.Refresh(); $idleCpu=($process.TotalProcessorTime.TotalSeconds-$cpuBefore)/2*100
    $samples.Add((Memory 'idle'))
    Stop-Dock; Start-Dock; Open-Behavior
    Assert ((Send ([MonitorProbe]::GetDlgItem($panel,300)) 0xf0).ToInt64() -eq 1) 'On preference did not survive restart.'
    Close-Panel; Assert-Display $primary 'startup uses configured display, not last followed display'
    Stop-Dock
    $result=[ordered]@{passed=$true;checks=$checks;input='SendInput absolute virtual-desktop motion through Raw Input';
        displays=@($displays | ForEach-Object { [pscustomobject]@{device=$_.Info.Device;bounds=$_.Info.Bounds;work=$_.Info.Work} });
        observed_dpi=$observedDpi;fullscreen=$fullscreenResult;idle_cpu_one_core_percent=[Math]::Round($idleCpu,3);
        steady_resources=@{before=$beforeCycles;after=$afterCycles};samples=@($samples.ToArray())}
    $result | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $Report -Encoding utf8
    Remove-Item -LiteralPath (Join-Path $outputFolder 'monitor-error.txt') -ErrorAction SilentlyContinue
    [pscustomobject]$result | Select-Object passed,checks,input,fullscreen,idle_cpu_one_core_percent
} catch {
    $_ | Out-String | Set-Content -LiteralPath (Join-Path $outputFolder 'monitor-error.txt') -Encoding utf8
    if ($main -ne [IntPtr]::Zero -and $process -and !$process.HasExited) {
        $point=[MonitorProbe+Point]::new(); [void][MonitorProbe]::GetPhysicalCursorPos([ref]$point)
        $rawAfter=[MonitorProbe]::GetProp($main,'WinDock.TestRawMouseCount').ToInt64()
        $edge=[MonitorProbe]::GetProp($main,'WinDock.TestMonitorEdge').ToInt32()
        Write-Host "Pointer=$($point.X),$($point.Y) raw_mouse=$rawBefore->$rawAfter edge=$edge dock=$(Dock-State | ConvertTo-Json -Compress)"
    }
    ConvertTo-Json -InputObject @($samples.ToArray()) -Depth 5 | Set-Content -LiteralPath (Join-Path $outputFolder 'monitor-samples.json') -Encoding utf8
    throw
} finally {
    if ($fixture -ne [IntPtr]::Zero) { [void][MonitorProbe]::DestroyWindow($fixture) }
    if ($focusFixture -ne [IntPtr]::Zero) { [void][MonitorProbe]::DestroyWindow($focusFixture) }
    if ($process -and !$process.HasExited) {
        [void][MonitorProbe]::PostMessage($main,0x1f,[IntPtr]::Zero,[IntPtr]::Zero)
        [void][MonitorProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
        if ($main -eq [IntPtr]::Zero) { [void]$process.CloseMainWindow() }
        if (!$process.WaitForExit(5000)) { throw "Display test instance did not close: $profile" }
    }
    [void][MonitorProbe]::SetCursorPos($cursor.X,$cursor.Y)
    [void][MonitorProbe]::SetForegroundWindow($foreground)
    if ($previousDpi -ne [IntPtr]::Zero) { [void][MonitorProbe]::SetThreadDpiAwarenessContext($previousDpi) }
}
