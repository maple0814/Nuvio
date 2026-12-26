param([string]$Report = '', [ValidateSet('release','debug')][string]$Preset = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'ui-test-common.ps1')
$exe = Join-Path $root "out/build/$Preset/Nuvio.exe"
if (!$Report) { $Report = Join-Path $root 'out/reports/task-manager/results.json' }
$Report = [IO.Path]::GetFullPath($Report)
$directory = Split-Path $Report
[void][IO.Directory]::CreateDirectory($directory)
$profile = New-DockTestProfile $exe $Report
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Collections.Generic;
using System.Text;
using System.Runtime.InteropServices;
public class TaskManagerTestProbe {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] public struct ListItem {
        public uint Mask; public int Item, SubItem; public uint State, StateMask;
        public IntPtr Text; public int TextCapacity, Image; public IntPtr Param; public int Indent,GroupId;
        public uint Columns; public IntPtr ColumnPointer, FormatPointer; public int Group;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls, string title);
    public static IntPtr Find(string cls) { return FindWindow(cls,null); }
    public static IntPtr FindTitle(string title) { return FindWindow(null,title); }
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern int GetPrivateProfileInt(string section,string key,int fallback,string file);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window,int command);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window,out Rect rect);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hwnd,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window,int id);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window,uint message,IntPtr a,IntPtr b);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr window,uint message,IntPtr a,IntPtr b);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr window,uint message,IntPtr a,string b);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr window,StringBuilder text,int count);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window,IntPtr dc,uint flags);
    [DllImport("user32.dll")] public static extern void keybd_event(byte key,byte scan,uint flags,UIntPtr extra);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process,uint flags);
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access,bool inherit,int pid);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll")] static extern IntPtr VirtualAllocEx(IntPtr process,IntPtr address,UIntPtr size,uint allocation,uint protect);
    [DllImport("kernel32.dll")] static extern bool VirtualFreeEx(IntPtr process,IntPtr address,UIntPtr size,uint free);
    [DllImport("kernel32.dll")] static extern bool WriteProcessMemory(IntPtr process,IntPtr address,byte[] bytes,UIntPtr size,out UIntPtr written);
    [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr process,IntPtr address,byte[] bytes,UIntPtr size,out UIntPtr read);
    public static string Caption(IntPtr window) {
        var text = new StringBuilder(1024); GetWindowText(window,text,text.Capacity); return text.ToString();
    }
    public static void Key(byte key,bool down) { keybd_event(key,0,down?0u:2u,UIntPtr.Zero); }
    public static void Shortcut(byte key) {
        Key(0x11,true); Key(0x12,true); Key(key,true); Key(key,false); Key(0x12,false); Key(0x11,false);
    }
    public static void Sort(IntPtr list,int column) {
        var header = SendMessage(list,0x101f,IntPtr.Zero,IntPtr.Zero);
        int x = 0;
        for(int index=0;index<column;index++) x += SendMessage(list,0x101d,new IntPtr(index),IntPtr.Zero).ToInt32();
        x += SendMessage(list,0x101d,new IntPtr(column),IntPtr.Zero).ToInt32()/2;
        var point = new IntPtr((10<<16)|x);
        SendMessage(header,0x201,new IntPtr(1),point);
        SendMessage(header,0x202,IntPtr.Zero,point);
    }
    public static string Cell(IntPtr list,int pid,int row,int column,bool select=false) {
        var process = OpenProcess(0x38,false,pid);
        if(process==IntPtr.Zero) throw new Exception("Could not open test process for ListView query.");
        var memory = VirtualAllocEx(process,IntPtr.Zero,new UIntPtr(4096),0x3000,4);
        if(memory==IntPtr.Zero) { CloseHandle(process); throw new Exception("Could not allocate ListView request."); }
        var item = new ListItem {Item=row,SubItem=column,Text=IntPtr.Add(memory,512),TextCapacity=1024,
            State=3,StateMask=3};
        var local = Marshal.AllocHGlobal(Marshal.SizeOf(item));
        try {
            Marshal.StructureToPtr(item,local,false);
            var bytes = new byte[Marshal.SizeOf(item)]; Marshal.Copy(local,bytes,0,bytes.Length);
            UIntPtr transferred;
            if(!WriteProcessMemory(process,memory,bytes,new UIntPtr((uint)bytes.Length),out transferred)) throw new Exception("ListView write failed.");
            if(select) { SendMessage(list,0x102b,new IntPtr(row),memory); return ""; }
            SendMessage(list,0x1073,new IntPtr(row),memory);
            var text=new byte[2048];
            if(!ReadProcessMemory(process,IntPtr.Add(memory,512),text,new UIntPtr((uint)text.Length),out transferred)) throw new Exception("ListView read failed.");
            return Encoding.Unicode.GetString(text).Split('\0')[0];
        } finally { Marshal.FreeHGlobal(local); VirtualFreeEx(process,memory,UIntPtr.Zero,0x8000); CloseHandle(process); }
    }
}
'@
$checks = 0
function Assert-Tasks([bool]$condition,[string]$message) { $script:checks++; if (!$condition) { throw $message } }
function Rows { [int][TaskManagerTestProbe]::SendMessage($script:list,0x1004,[IntPtr]::Zero,[IntPtr]::Zero) }
function GridCount { [int][TaskManagerTestProbe]::SendMessage($script:grid,0x1004,[IntPtr]::Zero,[IntPtr]::Zero) }
function GridCell([int]$column) { [TaskManagerTestProbe]::Cell($script:grid,$process.Id,0,$column) }
function Invoke-TabCommand([int]$id) { [void][TaskManagerTestProbe]::SendMessage($manager,0x111,[IntPtr]$id,[IntPtr]::Zero) }
function Set-ProcessFilter([string]$text) { [void][TaskManagerTestProbe]::SendMessage($script:search,0x0c,[IntPtr]::Zero,$text) }
function Click([IntPtr]$owner,[int]$id) { [void][TaskManagerTestProbe]::PostMessage($owner,0x111,[IntPtr]$id,[IntPtr]::Zero) }
function Capture([IntPtr]$window,[string]$name) {
    $bounds=[TaskManagerTestProbe+Rect]::new()
    [void][TaskManagerTestProbe]::GetWindowRect($window,[ref]$bounds)
    $bitmap=[Drawing.Bitmap]::new($bounds.Right-$bounds.Left,$bounds.Bottom-$bounds.Top)
    $graphics=[Drawing.Graphics]::FromImage($bitmap)
    $dc=$graphics.GetHdc()
    try { [void][TaskManagerTestProbe]::PrintWindow($window,$dc,2) } finally { $graphics.ReleaseHdc($dc) }
    $bitmap.Save((Join-Path $directory $name))
    $graphics.Dispose(); $bitmap.Dispose()
}
$config=Join-Path $profile 'prototype.ini'
[IO.File]::WriteAllText($config,"[Dock]
Language=1
ShowStatusBar=0
TaskManagerEnabled=1
TaskManagerHotkeyKey=122
",[Text.Encoding]::Unicode)
$context=[TaskManagerTestProbe]::SetThreadDpiAwarenessContext([IntPtr]::new(-4))
$originalForeground=[TaskManagerTestProbe]::GetForegroundWindow()
$process=$null
$fixture=$null
try {
    $process=Start-DockTestProcess $exe $profile
    Wait-DockTestState { $script:main=[TaskManagerTestProbe]::Find('WinDock.VisualPrototype'); $script:main -ne [IntPtr]::Zero } 'Dock did not start.'
    Start-Sleep -Milliseconds 500
    # Actual system input exercises global shortcut registration and delivery.
    [TaskManagerTestProbe]::Shortcut(0x7a)
    Wait-DockTestState { $script:manager=[TaskManagerTestProbe]::Find('Nuvio.TaskManager'); $script:manager -ne [IntPtr]::Zero -and [TaskManagerTestProbe]::IsWindowVisible($script:manager) } 'Configured global shortcut did not open Task Manager.'
    $script:list=[TaskManagerTestProbe]::GetDlgItem($manager,511)
    $script:search=[TaskManagerTestProbe]::GetDlgItem($manager,510)
    Wait-DockTestState { (Rows) -gt 20 } 'Process snapshot did not populate.'
    Assert-Tasks ([TaskManagerTestProbe]::Caption($manager) -match 'Nuvio') 'Task Manager title is missing.'
    $total=Rows
    Set-ProcessFilter 'nuvio.exe'
    Assert-Tasks ((Rows) -eq 1) 'Process name search did not isolate Nuvio.'
    Wait-DockTestState { [TaskManagerTestProbe]::Cell($list,$process.Id,0,2) -ne '—' } 'CPU did not update after the baseline.'
    Assert-Tasks ([TaskManagerTestProbe]::Cell($list,$process.Id,0,1) -eq "$($process.Id)") 'PID column is incorrect.'
    Assert-Tasks ([double][TaskManagerTestProbe]::Cell($list,$process.Id,0,3) -gt 0) 'Working set is unavailable for Nuvio.'
    Set-ProcessFilter 'not-a-real-process-7e63a1'
    Assert-Tasks ((Rows) -eq 0) 'Empty search should have no rows.'
    Capture $manager 'task-manager-empty-zh.png'
    Set-ProcessFilter ''
    # Give the live graphs multiple real samples before freezing for sort assertions.
    Start-Sleep -Seconds 8
    Click $manager 514
    Start-Sleep -Milliseconds 150
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,514)) -match '继续|Resume') 'Pause state did not update.'
    [TaskManagerTestProbe]::Sort($list,1)
    $pidValues = for ($row=0; $row -lt [Math]::Min(10,(Rows)); $row++) { [int][TaskManagerTestProbe]::Cell($list,$process.Id,$row,1) }
    Assert-Tasks (($pidValues -join ',') -eq (($pidValues | Sort-Object) -join ',')) 'PID sort is incorrect.'
    [TaskManagerTestProbe]::Sort($list,3)
    $memoryValues = for ($row=0; $row -lt [Math]::Min(10,(Rows)); $row++) { [double][TaskManagerTestProbe]::Cell($list,$process.Id,$row,3) }
    Assert-Tasks (($memoryValues -join ',') -eq (($memoryValues | Sort-Object -Descending) -join ',')) 'Memory sort is incorrect.'
    Capture $manager 'task-manager-zh.png'
    Click $manager 531
    Start-Sleep -Milliseconds 100
    Assert-Tasks ([TaskManagerTestProbe]::IsWindowVisible($list)) 'Process tree view did not keep the process list visible.'
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,531)) -match '进程树|Tree') 'Process tree view control is missing.'
    Capture $manager 'task-manager-tree-zh.png'
    Click $manager 532
    Start-Sleep -Milliseconds 100
    Assert-Tasks (![TaskManagerTestProbe]::IsWindowVisible($list)) 'Resource distribution view did not hide the process list.'
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,532)) -match '资源分布|Usage') 'Resource distribution control is missing.'
    Capture $manager 'task-manager-distribution-zh.png'
    Invoke-TabCommand 552
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,554)) -match 'MiB') 'Memory ranking did not use working sets.'
    Invoke-TabCommand 554
    Invoke-TabCommand 553
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,554)) -match 'iB/s') 'I/O ranking did not display a rate.'
    Click $manager 530
    Start-Sleep -Milliseconds 100
    Assert-Tasks ([TaskManagerTestProbe]::IsWindowVisible($list)) 'List view did not restore the process list.'
    Click $manager 521
    Start-Sleep -Milliseconds 100
    Assert-Tasks (![TaskManagerTestProbe]::IsWindowVisible($list)) 'Performance page did not hide the process list.'
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,527)) -match '磁盘|Disk') 'Performance metrics did not load.'
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,529)) -match 'GPU') 'GPU metric control is missing.'
    Capture $manager 'task-manager-performance-zh.png'
    foreach ($id in 526..529) {
        Invoke-TabCommand $id
        Assert-Tasks ([TaskManagerTestProbe]::IsWindowVisible([TaskManagerTestProbe]::GetDlgItem($manager,524))) 'Performance summary is missing.'
    }
    Click $manager 522
    Start-Sleep -Milliseconds 100
    Assert-Tasks (![TaskManagerTestProbe]::IsWindowVisible($list)) 'History page did not hide the process list.'
    Capture $manager 'task-manager-history-zh.png'
    $script:grid=[TaskManagerTestProbe]::GetDlgItem($manager,536)
    Invoke-TabCommand 533
    Assert-Tasks ([TaskManagerTestProbe]::IsWindowVisible($grid) -and ![TaskManagerTestProbe]::IsWindowVisible($list)) 'Startup did not switch tables.'
    Assert-Tasks (![TaskManagerTestProbe]::IsWindowEnabled([TaskManagerTestProbe]::GetDlgItem($manager,543))) 'Startup action requires a selection.'
    Start-Sleep -Milliseconds 450
    Capture $manager 'task-manager-startup-zh.png'
    Set-ProcessFilter 'no-startup-7e63a1'
    Assert-Tasks ((GridCount) -eq 0) 'Startup search failed.'
    Invoke-TabCommand 534
    Wait-DockTestState { (GridCount) -gt 0 } 'Services did not load or inherited the startup filter.'
    Invoke-TabCommand 538
    Assert-Tasks ((GridCount) -gt 0 -and (GridCell 3) -match '运行中|Running') 'Running filter is incorrect.'
    [void][TaskManagerTestProbe]::Cell($grid,$process.Id,0,0,$true)
    Assert-Tasks (![TaskManagerTestProbe]::IsWindowEnabled([TaskManagerTestProbe]::GetDlgItem($manager,544))) 'Running service can be started twice.'
    Capture $manager 'task-manager-services-zh.png'
    Invoke-TabCommand 539
    Assert-Tasks ((GridCount) -gt 0 -and (GridCell 3) -match '已停止|Stopped') 'Stopped service filter failed.'
    Invoke-TabCommand 537
    Set-ProcessFilter 'RpcSs'
    Assert-Tasks ((GridCount) -gt 0) 'Service name search failed.'
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
    $datagram=[Net.Sockets.UdpClient]::new([Net.IPEndPoint]::new([Net.IPAddress]::Loopback,0))
    try {
        $listener.Start()
        $tcpPort=$listener.LocalEndpoint.Port
        $udpPort=$datagram.Client.LocalEndPoint.Port
        Invoke-TabCommand 535
        Wait-DockTestState { (GridCount) -gt 0 } 'Port inventory did not load.'
        Invoke-TabCommand 538
        Invoke-TabCommand 541
        Set-ProcessFilter "$tcpPort"
        Assert-Tasks ((GridCount) -gt 0 -and (GridCell 1) -eq "$PID" -and (GridCell 3) -eq "127.0.0.1:$tcpPort") 'Wrong TCP port or owner.'
        Assert-Tasks ((GridCell 5) -match '监听|Listening') 'Wrong TCP state.'
        Invoke-TabCommand 542
        Set-ProcessFilter "$udpPort"
        Assert-Tasks ((GridCount) -gt 0 -and (GridCell 2) -eq 'UDP' -and (GridCell 3) -eq "127.0.0.1:$udpPort") 'UDP address or protocol is wrong.'
        Assert-Tasks ((GridCell 1) -eq "$PID" -and (GridCell 4) -eq '—') 'Wrong UDP owner or remote address.'
        Invoke-TabCommand 540
        Set-ProcessFilter '127.0.0.1'
        Capture $manager 'task-manager-ports-zh.png'
        # Compact details replace the list. A cross-tab jump must reveal the owner, even after that view was open.
        $normalBounds=[TaskManagerTestProbe+Rect]::new()
        [void][TaskManagerTestProbe]::GetWindowRect($manager,[ref]$normalBounds)
        $dpi=[TaskManagerTestProbe]::GetDpiForWindow($manager)
        [void][TaskManagerTestProbe]::SetWindowPos($manager,[IntPtr]::Zero,0,0,[int](850*$dpi/96),[int](640*$dpi/96),6)
        Invoke-TabCommand 520
        Invoke-TabCommand 523
        Assert-Tasks (![TaskManagerTestProbe]::IsWindowVisible($list)) 'Compact details did not replace the process list.'
        Invoke-TabCommand 534
        Invoke-TabCommand 535
        Wait-DockTestState { (GridCount) -gt 0 } 'Rapid service/port switching did not load the port table.'
        Invoke-TabCommand 541
        Set-ProcessFilter "$tcpPort"
        [void][TaskManagerTestProbe]::Cell($grid,$process.Id,0,0,$true)
        Invoke-TabCommand 547
        $position=[int][TaskManagerTestProbe]::SendMessage($list,0x100c,[IntPtr](-1),[IntPtr]2)
        Assert-Tasks ([TaskManagerTestProbe]::IsWindowVisible($list) -and $position -ge 0 -and [TaskManagerTestProbe]::Cell($list,$process.Id,$position,1) -eq "$PID") 'Go to process failed to select the socket owner.'
        [void][TaskManagerTestProbe]::SetWindowPos($manager,[IntPtr]::Zero,0,0,($normalBounds.Right-$normalBounds.Left),($normalBounds.Bottom-$normalBounds.Top),6)
        Invoke-TabCommand 535
        Wait-DockTestState { (GridCount) -gt 0 } 'Port filter was lost after navigating.'
        Assert-Tasks ((GridCell 3) -eq "127.0.0.1:$tcpPort") 'Port search was not restored.'
        Set-ProcessFilter ''
        Invoke-TabCommand 540
    } finally { $listener.Stop(); $datagram.Dispose() }
    Click $manager 520
    Start-Sleep -Milliseconds 100
    Assert-Tasks ([TaskManagerTestProbe]::IsWindowVisible($list)) 'Process navigation did not restore the process list.'
    Click $manager 515
    Start-Sleep -Milliseconds 200
    Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,514)) -match '暂停|Pause') 'Refresh did not resume sampling.'
    # A separate, disposable window provides the only termination target.
    $fixtureSource=@'
using System;
using System.Windows.Forms;
public class TaskManagerFixture {
    [STAThread] public static void Main() { Application.Run(new Form {Text="Nuvio Task Manager Fixture 7e63a1",Width=360,Height=180}); }
}
'@
    $fixturePath=Join-Path $directory ('TaskManagerFixture-' + [guid]::NewGuid().ToString('N') + '.exe')
    Add-Type -TypeDefinition $fixtureSource -ReferencedAssemblies System.Windows.Forms,System.Drawing -OutputAssembly $fixturePath -OutputType WindowsApplication
    $fixture=Start-Process -FilePath $fixturePath -PassThru -WindowStyle Hidden
    Wait-DockTestState { $script:fixtureWindow=[TaskManagerTestProbe]::FindTitle('Nuvio Task Manager Fixture 7e63a1'); $script:fixtureWindow -ne [IntPtr]::Zero } 'Fixture window did not start.'
    [void][TaskManagerTestProbe]::ShowWindow($fixtureWindow,5)
    [void][TaskManagerTestProbe]::SetForegroundWindow($manager)
    Click $manager 513
    Start-Sleep -Milliseconds 150
    Assert-Tasks ((Rows) -gt 0 -and (Rows) -lt $total) 'Windowed apps did not filter background processes.'
    Set-ProcessFilter 'Nuvio Task Manager Fixture 7e63a1'
    Wait-DockTestState { (Rows) -eq 1 } 'Window title search did not find the fixture.'
    [void][TaskManagerTestProbe]::Cell($list,$process.Id,0,0,$true)
    Assert-Tasks ([TaskManagerTestProbe]::IsWindowEnabled([TaskManagerTestProbe]::GetDlgItem($manager,516))) 'Window activation is disabled for a visible application.'
    Click $manager 516
    Wait-DockTestState { [TaskManagerTestProbe]::GetForegroundWindow() -eq $fixtureWindow } 'Switch to did not activate the selected window.'
    [void][TaskManagerTestProbe]::SetForegroundWindow($manager)
    Click $manager 512
    Set-ProcessFilter 'TaskManagerFixture'
    Wait-DockTestState { (Rows) -eq 1 } 'Fixture process was not found.'
    [void][TaskManagerTestProbe]::Cell($list,$process.Id,0,0,$true)
    Start-Sleep -Milliseconds 1200
    Assert-Tasks ([int][TaskManagerTestProbe]::SendMessage($list,0x100c,[IntPtr](-1),[IntPtr]2) -eq 0) 'Selection did not survive refresh.'
    Click $manager 518
    Wait-DockTestState { [TaskManagerTestProbe]::Find('#32770') -ne [IntPtr]::Zero } 'End process confirmation did not appear.'
    $confirmation=[TaskManagerTestProbe]::Find('#32770')
    Click $confirmation 7
    Start-Sleep -Milliseconds 200
    Assert-Tasks (!$fixture.HasExited) 'Cancel ended the fixture.'
    Click $manager 518
    Wait-DockTestState { [TaskManagerTestProbe]::Find('#32770') -ne [IntPtr]::Zero } 'Second confirmation did not appear.'
    Click ([TaskManagerTestProbe]::Find('#32770')) 6
    Assert-Tasks ($fixture.WaitForExit(5000)) 'Confirmed termination did not end the fixture.'
    Wait-DockTestState { (Rows) -eq 0 } 'Exited process remained in filtered results.'
    Set-ProcessFilter 'nuvio.exe'
    Wait-DockTestState { (Rows) -eq 1 } 'Could not restore self process filter.'
    [void][TaskManagerTestProbe]::Cell($list,$process.Id,0,0,$true)
    Click $manager 518
    Start-Sleep -Milliseconds 200
    Assert-Tasks (!$process.HasExited -and [TaskManagerTestProbe]::Find('#32770') -eq [IntPtr]::Zero) 'Self termination protection failed.'
    Set-ProcessFilter ''
    $resourcesBefore=[TaskManagerTestProbe]::GetGuiResources($process.Handle,0)
    foreach ($cycle in 1..5) {
        [void][TaskManagerTestProbe]::PostMessage($manager,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
        Wait-DockTestState { ![TaskManagerTestProbe]::IsWindowVisible($manager) } 'Close did not hide Task Manager.'
        [TaskManagerTestProbe]::Shortcut(0x7a)
        Wait-DockTestState { [TaskManagerTestProbe]::IsWindowVisible($manager) } 'Shortcut did not reopen Task Manager.'
    }
    $resourcesAfter=[TaskManagerTestProbe]::GetGuiResources($process.Handle,0)
    Assert-Tasks ($resourcesAfter -le $resourcesBefore+4) 'GDI resources grew during repeated reopening.'
    [void][TaskManagerTestProbe]::PostMessage($main,0x802c,[IntPtr]::Zero,[IntPtr]::Zero)
    Wait-DockTestState { $script:panel=[TaskManagerTestProbe]::Find('WinDock.Settings'); $script:panel -ne [IntPtr]::Zero } 'Settings did not open.'
    Click $panel 209
    Wait-DockTestState { [TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($panel,426)) -match '打开任务管理器' } 'Task Manager settings labels are missing.'
    Capture $panel 'task-manager-settings-zh.png'
    Click $panel 424
    Start-Sleep -Milliseconds 150
    [TaskManagerTestProbe]::Shortcut(0x79)
    Wait-DockTestState { [TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($panel,423)) -match 'F10' } 'Shortcut recording did not update Task Manager settings.'
    Assert-Tasks ([TaskManagerTestProbe]::GetPrivateProfileInt('Dock','TaskManagerHotkeyKey',0,$config) -eq 121) 'Recorded Task Manager shortcut was not saved.'
    [void][TaskManagerTestProbe]::PostMessage($manager,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Wait-DockTestState { ![TaskManagerTestProbe]::IsWindowVisible($manager) } 'Task Manager did not hide before testing the new shortcut.'
    [TaskManagerTestProbe]::Shortcut(0x79)
    Wait-DockTestState { [TaskManagerTestProbe]::IsWindowVisible($manager) } 'Recorded shortcut did not open Task Manager.'
    [void][TaskManagerTestProbe]::ShowWindow($manager,6)
    Start-Sleep -Milliseconds 1500
    $process.Refresh(); $minimizedCpuBefore=$process.TotalProcessorTime.TotalSeconds
    Start-Sleep -Milliseconds 2500
    $process.Refresh(); $minimizedCpu=100*($process.TotalProcessorTime.TotalSeconds-$minimizedCpuBefore)/2.5
    Assert-Tasks ($minimizedCpu -lt 5) 'Minimized window consumed excessive CPU.'
    [TaskManagerTestProbe]::Shortcut(0x79)
    Wait-DockTestState { [TaskManagerTestProbe]::GetForegroundWindow() -eq $manager } 'Shortcut did not restore the minimized window.'
    Click $panel 201
    Start-Sleep -Milliseconds 100
    Click $panel 215
    Wait-DockTestState { [TaskManagerTestProbe]::Caption($manager) -eq 'Nuvio Task Manager' } 'Language change did not reach Task Manager.'
    Capture $manager 'task-manager-en.png'
    $dpi=[TaskManagerTestProbe]::GetDpiForWindow($manager)
    [void][TaskManagerTestProbe]::SetWindowPos($manager,[IntPtr]::Zero,0,0,[int](850*$dpi/96),[int](640*$dpi/96),6)
    foreach ($id in 533..535) {
        Invoke-TabCommand $id
        Set-ProcessFilter ''
        Start-Sleep -Milliseconds 450
        Assert-Tasks ([TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($manager,$id)) -match '^(Startup|Services|Ports)$') 'Navigation did not switch to English.'
        Capture $manager "task-manager-$id-compact-en.png"
    }
    Invoke-TabCommand 520
    Click $panel 209
    Wait-DockTestState { [TaskManagerTestProbe]::Caption([TaskManagerTestProbe]::GetDlgItem($panel,426)) -eq 'Open Task Manager' } 'English settings labels are missing.'
    [void][TaskManagerTestProbe]::PostMessage($manager,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    [void][TaskManagerTestProbe]::PostMessage($panel,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 1500
    $process.Refresh(); $cpuBefore=$process.TotalProcessorTime.TotalSeconds
    Start-Sleep -Milliseconds 2500
    $process.Refresh(); $idleCpu=100*($process.TotalProcessorTime.TotalSeconds-$cpuBefore)/2.5
    Assert-Tasks ($idleCpu -lt 5) 'Hidden window consumed excessive CPU.'
    [void][TaskManagerTestProbe]::PostMessage($main,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    Assert-Tasks ($process.WaitForExit(5000)) 'Nuvio did not shut down with Task Manager loaded.'
    Assert-Tasks ($process.ExitCode -eq 0) 'Nuvio exited with an error.'
    [pscustomobject]@{passed=$true;checks=$checks;processes=$total;gdi_before=$resourcesBefore;gdi_after=$resourcesAfter;hidden_cpu_one_core_percent=$idleCpu;minimized_cpu_one_core_percent=$minimizedCpu;profile=$profile} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Report -Encoding UTF8
    Get-Content -LiteralPath $Report
} finally {
    if ($fixture -and !$fixture.HasExited) { $fixture.Kill(); [void]$fixture.WaitForExit(3000) }
    if ($process -and !$process.HasExited) {
        [void][TaskManagerTestProbe]::PostMessage([TaskManagerTestProbe]::Find('WinDock.VisualPrototype'),0x10,[IntPtr]::Zero,[IntPtr]::Zero)
        if (!$process.WaitForExit(3000)) { $process.Kill() }
    }
    [void][TaskManagerTestProbe]::SetForegroundWindow($originalForeground)
    [void][TaskManagerTestProbe]::SetThreadDpiAwarenessContext($context)
}
