[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Runtime,
    [string]$BuildDir = (Join-Path (Split-Path $PSScriptRoot) 'build_update'),
    [ValidateSet('Original','Menus','MenusAndMovies')][string]$HdMedia = 'MenusAndMovies',
    [string]$Bios,
    [string]$CaptureCore,
    [string]$Cache,
    [ValidateRange(0,4096)][int]$Tile = 128,
    [ValidateRange(-1,32)][int]$Gpu = -1,
    [int[]]$Movies = @(24,25,26)
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'hd-upscale.ps1')
. (Join-Path $PSScriptRoot 'startup-media.ps1') -Runtime $Runtime -BuildDir $BuildDir -Cache $Cache
if ($HdMedia -ne 'Original') {
    $upscaleDir = Fetch 'https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip' 'ABC02804E17982A3BE33675E4D471E91EA374E65B70167ABC09E31ACB412802D' 'realesrgan-20220424'
    $upscale = Join-Path $upscaleDir 'realesrgan-ncnn-vulkan.exe'
    function Upscale([string]$InputDir,[string]$OutputDir,[string]$Label) {
        Invoke-HdUpscale -Exe $upscale -Models (Join-Path $upscaleDir 'models') -InputDirectory $InputDir -OutputDirectory $OutputDir -Label $Label -Tile $Tile -Gpu $Gpu
    }
    foreach ($disc in $discs) {
        Write-Host "Preparing HD media for $($disc.mode). This can take a long time; keep the PC connected to power."
        $discHash = (Get-FileHash -LiteralPath $disc.path -Algorithm SHA256).Hash.ToLowerInvariant()
        $work = Join-Path $Cache ($discHash + '-v2')
        New-Item -ItemType Directory -Force -Path $work | Out-Null
        $stage = Join-Path $work ('candidate-' + [guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $stage | Out-Null
        $original = Join-Path $work 'images-original'
        Write-Host "HD $($disc.mode): extracting original menu pictures (before neural processing)."
        $exportIndex = Join-Path $work 'images-original-verified.json'
        $exportValid = $false
        if (Test-Path -LiteralPath $exportIndex) {
            try {
                $exported = @(Get-Content -LiteralPath $exportIndex -Raw | ConvertFrom-Json)
                $exportValid = $exported.Count -gt 0
                foreach ($entry in $exported) {
                    if ($entry.name -notmatch '^[A-Za-z0-9_.-]+$') { $exportValid=$false; break }
                    $file = Join-Path $original $entry.name
                    if (!(Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $entry.sha256) { $exportValid=$false; break }
                }
            } catch { $exportValid=$false }
        }
        if (!$exportValid) {
            Run $media @('images',$disc.path,$original)
            @(Get-ChildItem -LiteralPath $original -File | ForEach-Object {
                [ordered]@{name=$_.Name;sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
            }) | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath $exportIndex -Encoding UTF8
        } else { Write-Host 'Verified original pictures reused.' }
        $images = Join-Path $work 'images-upscaled'
        # A completion stamp is created only after the whole group succeeds.
        if (!(Test-Path -LiteralPath (Join-Path $images 'complete.txt'))) {
            $inputImages = Join-Path $work 'image-input'
            New-Item -ItemType Directory -Force -Path $inputImages | Out-Null
            Get-ChildItem -LiteralPath $original -Filter '*.png' | Copy-Item -Destination $inputImages -Force
            Upscale $inputImages $images "HD $($disc.mode) menus"
            Run $media @('fit-images',$images)
            Set-Content -LiteralPath (Join-Path $images 'complete.txt') -Value 'realesrgan-x4plus-4x-v1' -Encoding ascii
        }
        Run $media @('fit-images',$images)
        $expectedImages = @(Get-ChildItem -LiteralPath $original -Filter '*.png' | ForEach-Object Name | Sort-Object)
        $actualImages = @(Get-ChildItem -LiteralPath $images -Filter '*.png' | ForEach-Object Name | Sort-Object)
        if (!$expectedImages.Count -or (Compare-Object $expectedImages $actualImages)) { throw "HD image set is incomplete for $($disc.mode)." }
        New-Item -ItemType Directory -Path (Join-Path $stage 'images') | Out-Null
        $bounded = Join-Path $work 'images-source-bounded-v1'
        Run $media @('compose-images',$original,$images,$bounded)
        Get-ChildItem -LiteralPath $bounded -Filter '*.png' | Copy-Item -Destination (Join-Path $stage 'images')
        Copy-Item -LiteralPath (Join-Path $original 'profile.txt') -Destination $stage
        $ui = Join-Path $work 'ui-indexed-scale4x-v2-pages'
        $uiDone = Join-Path $work 'ui-indexed-scale4x-v2-pages.complete'
        if (!(Test-Path -LiteralPath $uiDone)) {
            Write-Host "HD $($disc.mode): preparing indexed interface contours."
            Run $media @('ui',$disc.path,$ui)
            Set-Content -LiteralPath (Join-Path $work 'ui-tile-boundaries-v1.complete') -Value 'complete' -Encoding ascii
            Set-Content -LiteralPath $uiDone -Value 'complete' -Encoding ascii
        }

        $mapDone = Join-Path $work 'ui-map-boundaries-v1.complete'
        if (!(Test-Path -LiteralPath $mapDone)) {
            Run $media @('ui-maps',$disc.path,$ui)
            Set-Content -LiteralPath $mapDone -Value 'complete' -Encoding ascii
        }
        $tilesDone = Join-Path $work 'ui-tile-boundaries-v1.complete'
        if (!(Test-Path -LiteralPath $tilesDone)) {
            Run $media @('ui-tiles',$disc.path,$ui)
            Set-Content -LiteralPath $tilesDone -Value 'complete' -Encoding ascii
        }
        $keys = @(Get-Content -LiteralPath (Join-Path $ui 'index.txt') | Select-Object -Skip 1)
        if (!$keys.Count) { throw 'HD interface index is empty.' }
        foreach ($key in $keys) {
            if ($key -notmatch '^[0-9a-f]{16}$' -or !(Test-Path -LiteralPath (Join-Path $ui ($key+'.png')))) { throw 'HD interface cache is incomplete.' }
        }
        Copy-Item -LiteralPath $ui -Destination (Join-Path $stage 'ui') -Recurse
        $previousHd = Join-Path $Runtime "$($disc.mode)/hd"
        if ((Test-Path -LiteralPath (Join-Path $previousHd 'profile.txt')) -and
            (Get-Content -LiteralPath (Join-Path $previousHd 'profile.txt') -Raw).Trim() -eq $disc.profile -and
            (Test-Path -LiteralPath (Join-Path $previousHd 'movies'))) {
            Copy-Item -LiteralPath (Join-Path $previousHd 'movies') -Destination (Join-Path $stage 'movies') -Recurse
        }
        if ($HdMedia -eq 'MenusAndMovies' -and $disc.mode -in @('arcade','combined')) {
            New-Item -ItemType Directory -Force -Path (Join-Path $stage 'movies') | Out-Null
            foreach ($id in $Movies) {
                if ($id -notin @(24,25,26)) { throw 'Only full-screen movies 24, 25 and 26 are supported.' }
                $packed = Join-Path $work "$id-conservative-v1.gtm"
                if (!(Test-Path -LiteralPath $packed)) {
                    $frames = Join-Path $work "movie-$id-original"
                    if (!(Test-Path -LiteralPath (Join-Path $frames 'movie.txt'))) { Run $media @('movie',$disc.path,"$id",$frames) }
                    $inputFrames = Join-Path $work "movie-$id-input"
                    New-Item -ItemType Directory -Force -Path $inputFrames | Out-Null
                    Get-ChildItem -LiteralPath $frames -Filter '*.png' | ForEach-Object {
                        $link = Join-Path $inputFrames $_.Name
                        if (!(Test-Path -LiteralPath $link)) {
                            try { New-Item -ItemType HardLink -Path $link -Target $_.FullName -ErrorAction Stop | Out-Null }
                            catch { Copy-Item -LiteralPath $_.FullName -Destination $link }
                        }
                    }
                    $enhanced = Join-Path $work "movie-$id-upscaled"
                    Upscale $inputFrames $enhanced "HD $($disc.mode) movie $id"
                    Copy-Item -LiteralPath (Join-Path $frames 'movie.txt'),(Join-Path $frames 'audio.pcm') -Destination $enhanced -Force
                    Run $media @('pack',$enhanced,($packed+'.candidate'),$frames)
                    Run $media @('inspect',($packed+'.candidate'))
                    Move-Item -LiteralPath ($packed+'.candidate') -Destination $packed
                }
                Run $media @('inspect',$packed)
                Copy-Item -LiteralPath $packed -Destination (Join-Path $stage "movies/$id.gtm")
            }
        }
        $fontPack = Join-Path $work 'fonts-contours-xbr-regions-v2'
        if (!(Test-Path -LiteralPath (Join-Path $fontPack 'index.txt'))) {
            Write-Host "HD $($disc.mode): reconstructing fonts and HUD."
            Run $media @('fonts',$disc.path,$fontPack)
        }
        Copy-Item -LiteralPath $fontPack -Destination (Join-Path $stage 'fonts') -Recurse
        $previousHd = Join-Path $Runtime "$($disc.mode)/hd"
        if ((Test-Path -LiteralPath (Join-Path $previousHd 'startup.gtm')) -and
            (Test-Path -LiteralPath (Join-Path $previousHd 'profile.txt')) -and
            (Get-Content -LiteralPath (Join-Path $previousHd 'profile.txt') -Raw).Trim() -eq $disc.profile) {
            Copy-Item -LiteralPath (Join-Path $previousHd 'startup.gtm') -Destination $stage
            if (Test-Path -LiteralPath (Join-Path $previousHd 'startup-hd.gtm')) { Copy-Item -LiteralPath (Join-Path $previousHd 'startup-hd.gtm') -Destination $stage }
        }
        Write-HdManifest $stage $disc.profile
        Publish $stage (Join-Path $Runtime "$($disc.mode)/hd")
    }
}
if ($Bios) { Save-Gt2Startup $Bios $CaptureCore }
$originalStartup = Join-Path $Runtime 'startup.gtm'
if ($HdMedia -ne 'Original' -and (Test-Path -LiteralPath $originalStartup)) {
    $bootHash = (Get-FileHash -LiteralPath $originalStartup -Algorithm SHA256).Hash.ToLowerInvariant()
    $bootWork = Join-Path $Cache ("startup-$bootHash-hd-v1")
    $packed = Join-Path $bootWork 'startup-hd.gtm'
    if (!(Test-Path -LiteralPath $packed)) {
        $frames = Join-Path $bootWork 'original'
        Run $media @('unpack',$originalStartup,$frames)
        $inputFrames = Join-Path $bootWork 'input'
        New-Item -ItemType Directory -Force -Path $inputFrames | Out-Null
        # BIOS holds still frames for seconds; process each distinct image only once.
        $unique = @{}
        $mapping = @{}
        foreach ($frame in (Get-ChildItem -LiteralPath $frames -Filter '*.png' | Sort-Object Name)) {
            $hash = (Get-FileHash -LiteralPath $frame.FullName -Algorithm SHA256).Hash
            if (!$unique.ContainsKey($hash)) {
                $unique[$hash] = $frame.Name
                Copy-Item -LiteralPath $frame.FullName -Destination $inputFrames -Force
            }
            $mapping[$frame.Name] = $unique[$hash]
        }
        $uniqueOutput = Join-Path $bootWork 'unique-upscaled'
        Upscale $inputFrames $uniqueOutput 'HD PlayStation startup'
        $enhanced = Join-Path $bootWork 'upscaled'
        New-Item -ItemType Directory -Force -Path $enhanced | Out-Null
        foreach ($name in $mapping.Keys) {
            $source = Join-Path $uniqueOutput $mapping[$name]
            $target = Join-Path $enhanced $name
            if (!(Test-Path -LiteralPath $target)) {
                try { New-Item -ItemType HardLink -Path $target -Target $source -ErrorAction Stop | Out-Null }
                catch { Copy-Item -LiteralPath $source -Destination $target }
            }
        }
        Copy-Item -LiteralPath (Join-Path $frames 'movie.txt'),(Join-Path $frames 'audio.pcm') -Destination $enhanced -Force
        Run $media @('pack',$enhanced,($packed+'.candidate'))
        Run $media @('inspect',($packed+'.candidate'))
        Move-Item -LiteralPath ($packed+'.candidate') -Destination $packed
    }
    Run $media @('inspect',$packed)
    foreach ($disc in $discs) {
        $hd = Join-Path $Runtime "$($disc.mode)/hd"
        Copy-Item -LiteralPath $packed -Destination (Join-Path $hd 'startup-hd.gtm') -Force
        Write-HdManifest $hd $disc.profile
    }
    $candidate = Join-Path $bootWork ('publish-' + [guid]::NewGuid().ToString('N') + '.gtm')
    Copy-Item -LiteralPath $packed -Destination $candidate
    Publish $candidate (Join-Path $Runtime 'startup-hd.gtm')
}
Write-Host 'Prepared media is ready. Original disc data and saves were retained. Intermediate files remain in the cache for inspection/resume.'
