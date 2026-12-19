[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$BuildDir,
    [string]$Cache
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$Runtime = (Resolve-Path -LiteralPath $Runtime).Path
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
if (!$Cache) { $Cache = Join-Path $Runtime '.hd-work' }
$Cache = [IO.Path]::GetFullPath($Cache)
New-Item -ItemType Directory -Force -Path $Cache | Out-Null
$media = Join-Path $BuildDir 'gt2media.exe'
$inspect = Join-Path $BuildDir 'gt2install.exe'
function Run([string]$Exe, [string[]]$Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Asset preparation failed ($LASTEXITCODE): $Exe. Work is retained in $Cache." }
}
function Fetch([string]$Url, [string]$Hash, [string]$Name, [string]$ArchiveMember) {
    $extension = if ($ArchiveMember) { '.7z' } else { '.zip' }
    $zip = Join-Path $Cache ($Name + $extension)
    if (!(Test-Path -LiteralPath $zip) -or (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $Hash) {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest $Url -OutFile ($zip + '.download') -UseBasicParsing
        $actual = (Get-FileHash -LiteralPath ($zip + '.download') -Algorithm SHA256).Hash
        if ($actual -ne $Hash) { throw "The $Name download failed SHA-256 verification. Expected: $Hash. Received: $actual. URL: $Url. The downloaded archive was not extracted or executed. Retry with the current installer or supply a verified local tool." }
        Move-Item -LiteralPath ($zip + '.download') -Destination $zip -Force
    }
    # Re-extract verified bytes rather than trusting an executable left in the cache.
    $folder = Join-Path $Cache ($Name + '-' + [guid]::NewGuid().ToString('N'))
    if ($ArchiveMember) {
        # The versioned core bundle is 7z. Extract only the software PSX core.
        $tar = Join-Path $env:SystemRoot 'System32/tar.exe'
        $seven = Join-Path $env:ProgramFiles '7-Zip/7z.exe'
        # 7-Zip may be installed elsewhere (e.g. Scoop); Windows 10 tar.exe cannot decode the archive's LZMA.
        if (!(Test-Path -LiteralPath $seven)) {
            $found = Get-Command 7z.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) { $seven = $found.Source }
        }
        New-Item -ItemType Directory -Path $folder | Out-Null
        if (Test-Path -LiteralPath $seven) {
            & $seven x $zip "-o$folder" $ArchiveMember -y | Out-Null
        } elseif (Test-Path -LiteralPath $tar) {
            & $tar -xf $zip -C $folder $ArchiveMember
        } else { throw 'BIOS startup capture requires Windows tar.exe or 7-Zip to extract the core bundle. Install 7-Zip or supply -CaptureCore.' }
        if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath (Join-Path $folder $ArchiveMember) -PathType Leaf)) {
            throw 'Could not extract the BIOS capture core. Install current 7-Zip or supply -CaptureCore.'
        }
    } else { Expand-Archive -LiteralPath $zip -DestinationPath $folder }
    return $folder
}
function Publish([string]$Source, [string]$Destination) {
    # All sources are staging paths inside the preparation cache; destinations stay inside Runtime.
    $sourceFull = [IO.Path]::GetFullPath($Source)
    $destFull = [IO.Path]::GetFullPath($Destination)
    if (!$sourceFull.StartsWith($Cache.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase) -or
        !$destFull.StartsWith($Runtime.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Asset publication escaped its directory.' }
    $backup = $destFull + '.backup-' + [guid]::NewGuid().ToString('N')
    $hadOld = Test-Path -LiteralPath $destFull
    if ($hadOld) { Move-Item -LiteralPath $destFull -Destination $backup }
    try { Move-Item -LiteralPath $sourceFull -Destination $destFull }
    catch { if ($hadOld) { Move-Item -LiteralPath $backup -Destination $destFull }; throw }
}
function Write-HdManifest([string]$Folder,[string]$Profile) {
    $files = @(Get-ChildItem -LiteralPath $Folder -Recurse -File | Where-Object { $_.Name -ne 'manifest.json' } | ForEach-Object {
        [ordered]@{path=$_.FullName.Substring($Folder.Length+1).Replace('\','/');sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()}
    })
    [ordered]@{format=1;profile=$Profile;model='realesrgan-x4plus';scale=4;ui='indexed-scale4x-v2';fonts='palette-contours4x-v1';pictures='source-bounded-v1';video='source-bounded-v1';files=$files} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $Folder 'manifest.json') -Encoding UTF8
}
$discs = @()
foreach ($mode in @('arcade','simulation','combined')) {
    $path = Join-Path $Runtime "$mode/disc.raw2352"
    if (Test-Path -LiteralPath $path) {
        $json = & $inspect inspect $path
        if ($LASTEXITCODE -ne 0) { throw "Cannot inspect $mode." }
        $info = $json | ConvertFrom-Json
        $discs += [pscustomobject]@{ mode=$mode; path=$path; profile=$info.exeSha1 }
    }
}
if (!$discs.Count) { throw 'No installed discs.' }

function Save-Gt2Startup([string]$Bios, [string]$CaptureCore) {
    $Bios = (Resolve-Path -LiteralPath $Bios).Path
    if ((Get-Item -LiteralPath $Bios).Length -ne 524288) { throw 'Select a 512 KiB PS1 BIOS dump.' }
    if (!$CaptureCore) {
        # Pin a release archive: nightly/latest changes independently of this installer.
        $coreMember = 'RetroArch-Win64/cores/mednafen_psx_libretro.dll'
        $coreDir = Fetch 'https://buildbot.libretro.com/stable/1.22.2/windows/x86_64/RetroArch_cores.7z' '86B871E11B9B4772AC644B40A38F2C8E9449DA1F355EAE7DA08AA061148547B0' 'beetle-psx-retroarch-1.22.2' $coreMember
        $CaptureCore = Join-Path $coreDir $coreMember
    }
    $boot = Join-Path $Cache ('boot-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $boot | Out-Null
    # The core selects a regional filename. Actual firmware is always the user's dump.
    foreach ($name in @('scph5500.bin','scph5501.bin','scph5502.bin')) { Copy-Item -LiteralPath $Bios -Destination (Join-Path $boot $name) }
    $cue = Join-Path $boot 'disc.cue'
    [IO.File]::WriteAllText($cue,('FILE "'+$discs[0].path+'" BINARY' + "`n  TRACK 01 MODE2/2352`n    INDEX 01 00:00:00`n"),[Text.Encoding]::UTF8)
    $startup = Join-Path $boot 'startup.gtm'
    Run (Join-Path $BuildDir 'gt2bootcapture.exe') @($CaptureCore,$boot,$cue,$startup)
    Run $media @('inspect',$startup)
    foreach ($disc in $discs) {
        $hd = Join-Path $Runtime "$($disc.mode)/hd"
        New-Item -ItemType Directory -Force -Path $hd | Out-Null
        if ((Test-Path -LiteralPath (Join-Path $hd 'profile.txt')) -and (Get-Content -LiteralPath (Join-Path $hd 'profile.txt') -Raw).Trim() -ne $disc.profile) { throw 'Existing HD media belongs to a different disc profile.' }
        [IO.File]::WriteAllText((Join-Path $hd 'profile.txt'),$disc.profile,[Text.Encoding]::ASCII)
        Copy-Item -LiteralPath $startup -Destination (Join-Path $hd 'startup.gtm') -Force
        Write-HdManifest $hd $disc.profile
    }
    Publish $startup (Join-Path $Runtime 'startup.gtm')
}
