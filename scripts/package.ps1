param(
    [ValidatePattern('^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$')]
    [string]$Repository = 'maple0814/Nuvio',
    [string]$Tag,
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$versionMatch = [regex]::Match((Get-Content -LiteralPath (Join-Path $root 'CMakeLists.txt') -Raw),
    '(?m)^project\(Nuvio VERSION (\d+\.\d+\.\d+)\s')
if (!$versionMatch.Success) { throw 'Nuvio version not found in CMakeLists.txt.' }
$version = $versionMatch.Groups[1].Value
if ($Tag -and $Tag -cne "v$version") { throw "Expected tag v$version, received $Tag." }
$notes = Join-Path $root "docs/releases/v$version.md"
if (!(Test-Path -LiteralPath $notes -PathType Leaf)) { throw "Missing release notes: $notes" }
$dotnet = (Get-Command dotnet -CommandType Application).Source

$velopackVersion = '1.2.161'
$tools = Join-Path $root "out/dependencies/velopack-$velopackVersion"
$null = New-Item -ItemType Directory -Path $tools -Force
function Expand-VerifiedPackage($Name, $Url, $Hash) {
    $archive = Join-Path $tools "$Name.zip"
    $directory = Join-Path $tools $Name
    if (!(Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive).Hash -ne $Hash) {
        Invoke-WebRequest -Uri $Url -OutFile $archive -UseBasicParsing -TimeoutSec 300
    }
    if ((Get-FileHash -LiteralPath $archive).Hash -ne $Hash) { throw "SHA-256 mismatch: $Url" }
    Expand-Archive -LiteralPath $archive -DestinationPath $directory -Force
    return $directory
}

$sdk = Expand-VerifiedPackage 'native' `
    "https://github.com/velopack/velopack/releases/download/$velopackVersion/velopack_libc_$velopackVersion.zip" `
    '31DE8F2CF05A47BD5328A9F98B0C41AEC1582156F6075F1058B26941F7F17C20'
$cli = Expand-VerifiedPackage 'vpk' `
    "https://api.nuget.org/v3-flatcontainer/vpk/$velopackVersion/vpk.$velopackVersion.nupkg" `
    'AC9BE73846D9A7A76483F8684ABD1503CD50703B992727429DCDC045589C5E08'

& (Join-Path $PSScriptRoot 'build.ps1') -Preset release -UpdateRepository $Repository -VelopackSdk $sdk | Out-Host

$build = Join-Path $root 'out/build/release'
$work = Join-Path $root "out/package/$([guid]::NewGuid())"
$stage = Join-Path $work 'app'
$output = Join-Path $work 'release'
$null = New-Item -ItemType Directory -Path $stage, $output -Force
foreach ($file in @('Nuvio.exe', 'velopack_libc.dll')) {
    Copy-Item -LiteralPath (Join-Path $build $file) -Destination $stage
}
Copy-Item -LiteralPath (Join-Path $root 'LICENSE'), (Join-Path $root 'THIRD-PARTY-NOTICES.md'), `
    (Join-Path $root 'assets/icons/fluent-emoji-flat/LICENSE.txt') -Destination $stage

$packId = 'WinDockApp'
& $dotnet (Join-Path $cli 'tools/net10.0/any/vpk.dll') pack --packId $packId --packTitle Nuvio `
    --packVersion $version --packDir $stage --mainExe Nuvio.exe --channel win-x64 --runtime win-x64 `
    --icon (Join-Path $root 'assets/icons/windock.ico') --releaseNotes $notes --delta None --noPortable --msi `
    --outputDir $output | Out-Host
if ($LASTEXITCODE -ne 0) { throw 'Velopack packaging failed.' }
$msi = Join-Path $output "$packId-win-x64.msi"
& (Join-Path $PSScriptRoot 'set-msi-install-directory.ps1') -Path $msi -PackId $packId

& (Join-Path $PSScriptRoot 'build.ps1') -Preset portable -UpdateRepository $Repository | Out-Host
Copy-Item -LiteralPath (Join-Path $root 'out/build/portable/Nuvio.exe') `
    -Destination (Join-Path $output 'Nuvio-win-x64-Portable.exe')
Copy-Item -LiteralPath $msi `
    -Destination (Join-Path $output 'Nuvio-win-x64.msi')

$files = @('Nuvio-win-x64.msi', 'Nuvio-win-x64-Portable.exe',
    "WinDockApp-$version-win-x64-full.nupkg", 'releases.win-x64.json')
$destination = if ($OutputDirectory) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory) }
    else { Join-Path $root "out/releases/v$version" }
$null = New-Item -ItemType Directory -Path $destination -Force
$checksums = foreach ($file in $files) {
    $path = Join-Path $output $file
    $hash = (Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant()
    "$hash  $file"
}
foreach ($file in $files) {
    Copy-Item -LiteralPath (Join-Path $output $file) -Destination $destination
}
$checksums | Set-Content -LiteralPath (Join-Path $destination 'SHA256SUMS.txt') -Encoding Ascii
Write-Host "Release files: $destination"
return $destination
