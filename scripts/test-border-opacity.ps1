param([string]$Report = '', [ValidateSet('release','debug')][string]$Preset = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\build\$Preset\Nuvio.exe"
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
if (!$Report) { $Report = Join-Path $root 'out\reports\border-opacity\border.json' }
$outputFolder = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report))
[void][IO.Directory]::CreateDirectory($outputFolder)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class BorderProbe {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X,Y; }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string title);
    public static IntPtr Find(string cls) { return FindWindow(cls,null); }
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window,int id);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr window,uint message,IntPtr wparam,IntPtr lparam);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window,uint message,IntPtr wparam,IntPtr lparam);
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr window,int command);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window,out Rect bounds);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window,IntPtr dc,uint flags);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window,out uint process);
    public static bool OwnedBy(IntPtr window,int process) { uint owner; GetWindowThreadProcessId(window,out owner); return owner==process; }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileString(string section,string key,string value,string path);
    public static bool RemoveBorderPreference(string path) { return WritePrivateProfileString("Dock","BorderOpacity",null,path); }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileInt(string section,string key,int fallback,string path);
    public static int[] Compare(byte[] first,byte[] second,int width,int height,double scale) {
        int left=width,right=0,top=height,bottom=0,count=0,unexpected=0;
        for(int y=0;y<height;y++) for(int x=0;x<width;x++) {
            int p=(y*width+x)*4;
            if(first[p]==second[p]&&first[p+1]==second[p+1]&&first[p+2]==second[p+2]) continue;
            count++;left=Math.Min(left,x);right=Math.Max(right,x);top=Math.Min(top,y);bottom=Math.Max(bottom,y);
        }
        double radius=19*scale,cx=(left+right)/2.0,cy=(top+bottom)/2.0,hw=(right-left)/2.0,hh=(bottom-top)/2.0;
        for(int y=0;y<height;y++) for(int x=0;x<width;x++) {
            int p=(y*width+x)*4;
            if(first[p]==second[p]&&first[p+1]==second[p+1]&&first[p+2]==second[p+2]) continue;
            double qx=Math.Abs(x-cx)-(hw-radius),qy=Math.Abs(y-cy)-(hh-radius);
            double distance=Math.Min(Math.Max(qx,qy),0)+Math.Sqrt(Math.Pow(Math.Max(qx,0),2)+Math.Pow(Math.Max(qy,0),2))-radius;
            if(Math.Abs(distance)>4*scale) unexpected++;
        }
        return new[]{count,unexpected,left,top,right,bottom};
    }
}
'@
function Send($window,[uint32]$message,[long]$wparam=0,[long]$lparam=0) { [BorderProbe]::SendMessage($window,$message,[IntPtr]$wparam,[IntPtr]$lparam) }
function Click([int]$id) { [void](Send ([BorderProbe]::GetDlgItem($script:panel,$id)) 0xf5) }
function Track([int]$id,[int]$value,[int]$notification=4) {
    $control=[BorderProbe]::GetDlgItem($script:panel,$id)
    if ($control -eq [IntPtr]::Zero) { throw "Missing slider $id." }
    [void](Send $control 0x405 1 $value)
    [void](Send $script:panel 0x114 $notification $control.ToInt64())
}
function Assert($condition,[string]$message) { if (!$condition) { throw $message }; $script:checks++ }
function Find-Window([string]$className) {
    foreach ($attempt in 1..40) {
        $window=[BorderProbe]::Find($className)
        if ($window -ne [IntPtr]::Zero -and [BorderProbe]::OwnedBy($window,$script:process.Id)) { return $window }
        Start-Sleep -Milliseconds 50
    }
    throw "Missing window $className."
}
function Start-Dock {
    $script:process=Start-DockTestProcess $exe $profile
    $script:main=Find-Window 'WinDock.VisualPrototype'
    [void][BorderProbe]::ShowWindowAsync($script:main,4)
    Start-Sleep -Milliseconds 350
    [void](Send $script:main 0x111 12)
    $script:panel=Find-Window 'WinDock.Settings'
    Click 201
}
function Stop-Dock {
    [void][BorderProbe]::PostMessage($script:main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert ($script:process.WaitForExit(5000)) 'Border test instance did not close normally.'
    $script:panel=[IntPtr]::Zero
}
function Capture-Dock([string]$name) {
    Start-Sleep -Milliseconds 250
    $bounds=[BorderProbe+Rect]::new(); [void][BorderProbe]::GetWindowRect($script:main,[ref]$bounds)
    $image=[Drawing.Bitmap]::new($bounds.Right-$bounds.Left,$bounds.Bottom-$bounds.Top,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics=[Drawing.Graphics]::FromImage($image)
    try {
        $dc=$graphics.GetHdc()
        try { Assert ([BorderProbe]::PrintWindow($script:main,$dc,2)) 'Could not capture the Dock surface.' }
        finally { $graphics.ReleaseHdc($dc) }
        $image.Save((Join-Path $outputFolder "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
        return ,$image
    } catch { $image.Dispose(); throw }
    finally { $graphics.Dispose() }
}
function Pixel-Data($image) {
    $rectangle=[Drawing.Rectangle]::new(0,0,$image.Width,$image.Height)
    $data=$image.LockBits($rectangle,[Drawing.Imaging.ImageLockMode]::ReadOnly,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        if ($data.Stride -ne $image.Width*4) { throw 'Unexpected capture stride.' }
        $bytes=[byte[]]::new($data.Stride*$image.Height)
        [Runtime.InteropServices.Marshal]::Copy($data.Scan0,$bytes,0,$bytes.Length)
        return ,$bytes
    } finally { $image.UnlockBits($data) }
}
function Compare-Border($first,$second) {
    $result=[BorderProbe]::Compare((Pixel-Data $first),(Pixel-Data $second),$first.Width,$first.Height,[BorderProbe]::GetDpiForWindow($script:main)/96.0)
    Assert ($result[0] -gt 150) 'Changing border opacity had no visible effect.'
    Assert ($result[1] -eq 0) "Border opacity changed $($result[1]) pixels away from the outline."
    [pscustomobject]@{changed_pixels=$result[0];unexpected_interior_pixels=$result[1];bounds=@($result[2..5])}
}
$profile=New-DockTestProfile $exe $Report
$config=Join-Path $profile 'prototype.ini'
$checks=0; $process=$null; $main=[IntPtr]::Zero; $panel=[IntPtr]::Zero
$cursor=[BorderProbe+Point]::new(); [void][BorderProbe]::GetCursorPos([ref]$cursor)
try {
    [IO.File]::WriteAllText($config,"[Dock]`r`nLanguage=0`r`nAutoHide=0`r`nHideWindowsTaskbar=0`r`nAvoidFullscreen=0`r`nMaterial=1`r`nOpacity=80`r`nCornerRadius=19`r`n",[Text.Encoding]::Unicode)
    [void][BorderProbe]::SetCursorPos(20,20)
    foreach ($case in @(@($null,76),@('0',0),@('100',100),@('-20',0),@('140',100))) {
        $written=if($null -eq $case[0]) { [BorderProbe]::RemoveBorderPreference($config) } else { [BorderProbe]::WritePrivateProfileString('Dock','BorderOpacity',$case[0],$config) }
        Assert $written 'Could not prepare startup preference.'
        Start-Dock
        Assert ((Send ([BorderProbe]::GetDlgItem($panel,290)) 0x400).ToInt64() -eq $case[1]) "Startup BorderOpacity '$($case[0])' did not resolve to $($case[1])."
        Stop-Dock
    }
    Start-Dock
    $rendering=@()
    foreach ($mode in 0..2) {
        Click (252+$mode)
        Track 290 0; $first=Capture-Dock "dock-material-$mode-border-0"
        try {
            Track 290 100; $second=Capture-Dock "dock-material-$mode-border-100"
            try { $rendering+=Compare-Border $first $second }
            finally { $second.Dispose() }
        } finally { $first.Dispose() }
        Assert ([BorderProbe]::GetPrivateProfileInt('Dock','Opacity',0,$config) -eq 80) 'Border changed shelf opacity.'
    }
    Track 290 35
    Stop-Dock; Start-Dock
    Assert ((Send ([BorderProbe]::GetDlgItem($panel,290)) 0x400).ToInt64() -eq 35) 'Border opacity did not survive restart.'
    Click 241
    Assert ((Send ([BorderProbe]::GetDlgItem($panel,290)) 0x400).ToInt64() -eq 76) 'Reset appearance did not restore the border default.'
    Stop-Dock
    $result=[ordered]@{passed=$true;checks=$checks;startup='missing, zero, full, negative and over-limit';persistence='35% survives a normal restart; reset restores 76%';rendering=$rendering}
    $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $Report -Encoding utf8
    $result
} catch {
    $_ | Out-String | Set-Content -LiteralPath (Join-Path $outputFolder 'border-error.txt') -Encoding utf8
    throw
} finally {
    [void][BorderProbe]::SetCursorPos($cursor.X,$cursor.Y)
    if ($process -and !$process.HasExited) {
        [void][BorderProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
        if ($main -eq [IntPtr]::Zero) { [void]$process.CloseMainWindow() }
        if (!$process.WaitForExit(5000)) { throw "Border test instance did not close: $profile" }
    }
}
