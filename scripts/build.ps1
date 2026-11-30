param(
    [ValidateSet('release', 'debug', 'portable')]
    [string]$Preset = 'release',
    [string]$UpdateRepository = '',
    [string]$VelopackSdk = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) { throw 'Install the Visual Studio C++ desktop workload first.' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath
if (!$vs) { throw 'MSVC and Visual Studio CMake tools are required.' }

# Keep the developer environment local to this PowerShell process, not the system PATH.
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$env:VSLANG = '1033'
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninja = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
$includePrefix = ''
$compiler = (Get-Command cl.exe -ErrorAction Stop).Source
if (!(Test-Path -LiteralPath (Join-Path (Split-Path $compiler) '1033')) -and
    (Test-Path -LiteralPath (Join-Path (Split-Path $compiler) '2052'))) {
    # CMake can misdecode this prefix with a Chinese-only MSVC installation.
    $includePrefix = ([char]0x6ce8).ToString() + [char]0x610f + ': ' +
        [char]0x5305 + [char]0x542b + [char]0x6587 + [char]0x4ef6 + ': '
}

Push-Location -LiteralPath $root
try {
    & $cmake --preset $Preset "-DCMAKE_MAKE_PROGRAM=$ninja" "-DWINDOCK_CL_INCLUDE_PREFIX=$includePrefix" `
        "-DWINDOCK_UPDATE_REPOSITORY=$UpdateRepository" "-DWINDOCK_VELOPACK_SDK=$VelopackSdk"
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    & $cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    & (Join-Path (Split-Path $cmake) 'ctest.exe') --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw 'Unit tests failed.' }
    Write-Host "Ready: $(Join-Path $root "out\build\$Preset\Nuvio.exe")"
} finally {
    Pop-Location
}
