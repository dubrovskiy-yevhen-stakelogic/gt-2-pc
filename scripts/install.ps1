[CmdletBinding()]
param(
    [string[]]$DiscImage,
    [string]$InstallDir = (Join-Path (Split-Path $PSScriptRoot) 'runtime'),
    [string]$BuildDir = 'build_install',
    [switch]$SkipDependencies,
    [ValidateSet('Original','Menus','MenusAndMovies')][string]$HdMedia = 'Menus',
    [string]$Bios,
    [string]$CaptureCore,
    [switch]$NoBuild
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (!$PSBoundParameters.ContainsKey('HdMedia') -and !$DiscImage) {
    . (Join-Path $PSScriptRoot 'hd-upscale.ps1')
    $HdMedia = Select-HdMediaForInstall
}
$repo = Split-Path $PSScriptRoot
$InstallDir = [IO.Path]::GetFullPath($InstallDir)
if (!$PSBoundParameters.ContainsKey('InstallDir')) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.FolderBrowserDialog
    $dialog.Description = 'Choose where GT2 keeps discs, saves and media. Keep it outside the program folder.'
    $dialog.SelectedPath = $env:USERPROFILE
    if (Test-Path -LiteralPath $InstallDir) { $dialog.SelectedPath = $InstallDir }
    $dialog.ShowNewFolderButton = $true
    try {
        if ($dialog.ShowDialog() -ne 'OK') { throw 'No game data folder selected.' }
        $InstallDir = [IO.Path]::GetFullPath($dialog.SelectedPath)
    } finally { $dialog.Dispose() }
}
$build = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $repo $BuildDir }

function Refresh-ToolPath {
    $env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User') + ';' + $env:Path
    if (Test-Path "$env:ProgramFiles\CMake\bin") { $env:Path = "$env:ProgramFiles\CMake\bin;" + $env:Path }
    $sdk = @([Environment]::GetEnvironmentVariable('VULKAN_SDK','Machine'), $env:VULKAN_SDK)
    if (Test-Path 'C:\VulkanSDK') { $sdk += @(Get-ChildItem 'C:\VulkanSDK' -Directory | Sort-Object Name -Descending | ForEach-Object FullName) }
    foreach ($path in $sdk) { if ($path -and (Test-Path (Join-Path $path 'Bin\glslc.exe'))) { $env:VULKAN_SDK = $path; break } }
}
function Install-Dependency([string]$id, [string[]]$extra = @()) {
    if ($SkipDependencies) { throw "Missing dependency $id. Re-run without -SkipDependencies." }
    if (!(Get-Command winget.exe -ErrorAction SilentlyContinue)) { throw 'Install Microsoft App Installer (winget), then run INSTALL.bat again.' }
    & winget.exe install --exact --source winget --id $id --accept-source-agreements --accept-package-agreements --disable-interactivity @extra
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne 3010) { throw "Dependency installation failed: $id ($LASTEXITCODE)" }
    Refresh-ToolPath
}
function Find-Vs {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) { & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
}
function Invoke-InstallValidation([string]$Exe, [string[]]$Arguments, [string]$Log, [string]$Description) {
    # Windows PowerShell wraps native stderr as ErrorRecord objects. Preserve
    # those messages in the same log without losing the native exit status.
    $previousPreference = $ErrorActionPreference
    $exitCode = 1
    try {
        $ErrorActionPreference = 'Continue'
        $global:LASTEXITCODE = 1
        & $Exe @Arguments 2>&1 | ForEach-Object { $_.ToString() } |
            Set-Content -LiteralPath $Log -Encoding UTF8 -ErrorAction Stop
        $exitCode = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previousPreference }
    if ($exitCode -ne 0) {
        Get-Content -LiteralPath $Log -Tail 20 | ForEach-Object { Write-Host $_ }
        throw "$Description (exit code $exitCode). Full log: $Log. Staged files were retained; existing installed data was not replaced."
    }
}
Refresh-ToolPath
if (!$NoBuild) {
    if (!(Get-Command cmake.exe -ErrorAction SilentlyContinue)) { Install-Dependency 'Kitware.CMake' }
    if (!(Find-Vs)) {
        Install-Dependency 'Microsoft.VisualStudio.2022.BuildTools' @('--force', '--override', '--wait --passive --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
    }
    if (!$env:VULKAN_SDK -or !(Test-Path "$env:VULKAN_SDK\Bin\glslc.exe")) { Install-Dependency 'KhronosGroup.VulkanSDK' }
    if (!(Find-Vs)) { throw 'C++ Build Tools are still unavailable. Restart Windows if the installer requested it.' }
    if (!(Get-Command ninja.exe -ErrorAction SilentlyContinue) -and !(Test-Path (Join-Path (Find-Vs) 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'))) { Install-Dependency 'Ninja-build.Ninja' }
    & (Join-Path $repo 'build.cmd') $build 'install'
    if ($LASTEXITCODE -ne 0) { throw 'The source build failed; no installation was replaced.' }
    & ctest.exe --test-dir $build --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Regression tests failed; no installation was replaced.' }
}
$tool = Join-Path $build 'gt2install.exe'
$game = Join-Path $build 'gt2game.exe'
if (!(Test-Path -LiteralPath $tool) -or !(Test-Path -LiteralPath $game)) { throw 'Build outputs gt2game.exe and gt2install.exe are required.' }

if (!$DiscImage -or $DiscImage.Count -eq 0) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    $dialog.Title = 'Select GT2 Arcade, Simulation and/or Combined disc images'
    $dialog.Filter = 'PS1 disc images or archives|*.bin;*.cue;*.iso;*.zip;*.7z|All files|*.*'
    $dialog.Multiselect = $true
    if ($dialog.ShowDialog() -ne 'OK') { throw 'No disc image selected.' }
    $DiscImage = @($dialog.FileNames)
    $dialog.Dispose()
}
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
$job = Join-Path $InstallDir ('.install-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $job | Out-Null
$sources = @()
foreach ($inputPath in $DiscImage) {
    $source = (Resolve-Path -LiteralPath $inputPath).Path
    $extension = [IO.Path]::GetExtension($source).ToLowerInvariant()
    if ($extension -eq '.zip' -or $extension -eq '.7z') {
        $unpacked = Join-Path $job ([Guid]::NewGuid().ToString('N'))
        if ($extension -eq '.zip') { Expand-Archive -LiteralPath $source -DestinationPath $unpacked }
        else {
            $seven = "$env:ProgramFiles\7-Zip\7z.exe"
            if (!(Test-Path $seven)) { Install-Dependency '7zip.7zip' }
            & $seven x $source "-o$unpacked" -y
            if ($LASTEXITCODE -ne 0) { throw '7-Zip could not unpack the disc archive.' }
        }
        $images = @([IO.Directory]::EnumerateFiles($unpacked, '*', [IO.SearchOption]::AllDirectories) | Where-Object { [IO.Path]::GetExtension($_) -in '.bin','.iso' })
        if ($images.Count -eq 0) { throw 'Archive has no BIN or ISO images.' }
        $sources += $images
    } elseif ($extension -eq '.cue') {
        $cue = Get-Content -LiteralPath $source -Raw
        $files = [regex]::Matches($cue, '(?im)^\s*FILE\s+"([^"]+)"\s+BINARY\s*$')
        if ($files.Count -ne 1 -or $cue -notmatch '(?im)TRACK\s+0?1\s+MODE2/2352') { throw 'Use a single data-track MODE2/2352 BIN/CUE dump.' }
        $sources += (Resolve-Path -LiteralPath (Join-Path (Split-Path $source) $files[0].Groups[1].Value)).Path
    } else { $sources += $source }
}

$prepared = @()
$folders = @{}
foreach ($source in ($sources | Select-Object -Unique)) {
    $json = & $tool inspect $source
    if ($LASTEXITCODE -ne 0) { throw "Unsupported or damaged image: $source" }
    $info = $json | ConvertFrom-Json
    $mode = if ($info.combined) { 'combined' } else { $info.mode }
    $folder = if ($info.folder) { [string]$info.folder } else { $mode }
    if ($folders.ContainsKey($folder)) { throw "Select only one $folder disc." }
    $folders[$folder] = $true
    $hash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    $data = Join-Path $job $folder
    & $tool extract $source $data
    if ($LASTEXITCODE -ne 0) { throw "Extraction failed. Diagnostics and partial files remain in $job" }
    if ((Get-FileHash -LiteralPath (Join-Path $data 'disc.raw2352') -Algorithm SHA256).Hash -ne $hash) { throw 'Disc copy hash mismatch.' }
    Invoke-InstallValidation -Exe $game -Arguments @($data,'--scan-courses') -Log (Join-Path $data 'course-check.log') -Description 'Installed course validation failed'
    Invoke-InstallValidation -Exe $game -Arguments @($data,'--selftest','--cars','6') -Log (Join-Path $data 'selftest.log') -Description 'Installed physics self-test failed'
    $checks = Join-Path $build 'gt2checks.exe'
    if (!(Test-Path -LiteralPath $checks)) { throw 'gt2checks.exe is required to validate disc menus and media.' }
    Invoke-InstallValidation -Exe $checks -Arguments @($data) -Log (Join-Path $data 'media-check.log') -Description 'Installed menu/media regression checks failed'
    $assetHashes = @([IO.Directory]::EnumerateFiles((Join-Path $data 'assets'), '*', [IO.SearchOption]::AllDirectories) | ForEach-Object {
        [ordered]@{ path = $_.Substring($data.Length + 1).Replace('\','/'); sha256 = (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash }
    })
    [ordered]@{ format = 1; mode = $mode; combined = [bool]$info.combined; exeSha1 = $info.exeSha1; discSha256 = $hash; assets = $assetHashes } |
        ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $data 'install-manifest.json') -Encoding UTF8
    $prepared += [pscustomobject]@{ Folder = $folder; Data = $data }
}

# Publish only validated data. Keep old data and executables for rollback, and retain all saves.
$backup = Join-Path $InstallDir ('backup-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0,6))
New-Item -ItemType Directory -Path $backup | Out-Null
foreach ($item in $prepared) {
    $destination = Join-Path $InstallDir $item.Folder
    if (Test-Path -LiteralPath $destination) { Move-Item -LiteralPath $destination -Destination (Join-Path $backup $item.Folder) }
    Move-Item -LiteralPath $item.Data -Destination $destination
}
foreach ($name in @('gt2game.exe','gt2install.exe') + @(if (Test-Path -LiteralPath (Join-Path $build 'openxr_loader.dll')) { 'openxr_loader.dll' })) {
    $destination = Join-Path $InstallDir $name
    if (Test-Path -LiteralPath $destination) { Copy-Item -LiteralPath $destination -Destination (Join-Path $backup $name) }
    Copy-Item -LiteralPath (Join-Path $build $name) -Destination $destination -Force
}
$launcher = @'
@echo off
setlocal
cd /d "%~dp0"
"%~dp0gt2game.exe" --player %*
if errorlevel 1 pause
'@
[IO.File]::WriteAllText((Join-Path $InstallDir 'PLAY.bat'), $launcher, [Text.Encoding]::ASCII)
foreach ($obsolete in @('PLAY-PC.bat','PLAY-2D.bat','TRY-GT4-MODELS-DESKTOP.bat','TRY-GT4-MODELS-VR.bat',
        'gt2_arcade.bat','gt2_race.bat','gt2_sim.bat','run_race.bat')) {
    $path = Join-Path $InstallDir $obsolete
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        Move-Item -LiteralPath $path -Destination (Join-Path $backup $obsolete)
    }
}
[IO.File]::WriteAllText((Join-Path $InstallDir 'PLAY-PCVR.bat'), $launcher.Replace('--player', '--player --vr'), [Text.Encoding]::ASCII)
foreach ($runtime in @('META','STEAMVR','VD')) {
    $policy = if ($runtime -eq 'VD') { 'vdxr' } else { $runtime.ToLowerInvariant() }
    $selected = $launcher.Replace('--player', '--player --vr').Replace('setlocal',
        "setlocal`r`nset `"XR_RUNTIME_JSON=`"`r`nset `"GT2_XR_RUNTIME=$policy`"")
    [IO.File]::WriteAllText((Join-Path $InstallDir "PLAY-PCVR-$runtime.bat"), $selected, [Text.Encoding]::ASCII)
}
foreach ($mode in 'arcade','simulation','combined') {
    foreach ($legacy in @("PLAY-$mode.bat", "PLAY-PCVR-$mode.bat")) {
        $path = Join-Path $InstallDir $legacy
        if (Test-Path -LiteralPath $path) {
            Move-Item -LiteralPath $path -Destination (Join-Path $backup $legacy)
        }
    }
    if (Test-Path -LiteralPath (Join-Path $InstallDir $mode)) {
        New-Item -ItemType Directory -Force -Path (Join-Path $InstallDir "saves\$mode") | Out-Null
    }
}
[IO.File]::WriteAllText((Join-Path $repo 'install-location.txt'), $InstallDir, [Text.Encoding]::UTF8)
if ($HdMedia -ne 'Original' -or $Bios) {
    & (Join-Path $PSScriptRoot 'prepare-hd.ps1') -Runtime $InstallDir -BuildDir $build -HdMedia $HdMedia -Bios $Bios -CaptureCore $CaptureCore
}
Write-Host "Ready: $InstallDir"
Write-Host 'Use PLAY.bat for desktop, PLAY-PCVR-META.bat for Meta Link, PLAY-PCVR-STEAMVR.bat for SteamVR, or PLAY-PCVR-VD.bat for Virtual Desktop (VDXR). PLAY-PCVR.bat selects automatically.'
Write-Host "Existing data is preserved in $backup. Installation staging is in $job."
