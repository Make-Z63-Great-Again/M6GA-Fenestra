<#
.SYNOPSIS
Build the Z6III C2.01 Fenestra card package without tests or QEMU.
.DESCRIPTION
Compiles card-core, card-port, remaining legacy WLMs and debug_bridge in parallel,
reusing cached outputs under <Worktree>\build\card-pkg when input fingerprints
match. The assembled package contains FENESTRA\, FEATURES.txt and
SHA256SUMS.txt. Supplying -Luts copies that directory to FENESTRA\LUTS\.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Worktree,

    [string]$Out,

    [string]$Luts,

    # Optional M6GA-Plugins plugin directories. Each replaces the same-id
    # wlm-src module (or adds it when it only lives in M6GA-Plugins).
    [string[]]$PluginDir = @(),

    # Optional explicit WLM selection. Used for <=8-plugin QEMU test cards.
    [string[]]$WlmIds = @(),

    # Optional prebuilt card-core directory (FENESTRA\BOOT.BIN, core.json,
    # main.bin). Business/Port-only changes must reuse it instead of rebuilding.
    [string]$CoreInput,
    # Skip generating FENESTRA\BOOTPKG.BIN (for A/B testing fallback load).
    [switch]$NoBootPkg,
    [ValidateRange(1, 256)]
    [int]$Jobs = [Environment]::ProcessorCount
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$totalWatch = [Diagnostics.Stopwatch]::StartNew()
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Get-ExistingDirectory {
    param([string]$Path, [string]$Label)
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction Stop
    if (-not $item.PSIsContainer) { throw "$Label is not a directory: $($item.FullName)" }
    return $item.FullName.TrimEnd('\', '/')
}

function Get-FullOutputPath {
    param([string]$Path)
    if ([IO.Path]::IsPathRooted($Path)) {
        return [IO.Path]::GetFullPath($Path).TrimEnd('\', '/')
    }
    return [IO.Path]::GetFullPath((Join-Path (Get-Location).ProviderPath $Path)).TrimEnd('\', '/')
}

function Assert-NotCardDrive {
    param([string]$Path, [string]$Label)
    if ($Path -match '^[Ee]:') {
        throw "Refusing to access drive E: for ${Label}: $Path"
    }
}

function Assert-NoReparse {
    param([string]$Path, [string]$Label)
    if (-not (Test-Path -LiteralPath $Path)) { return }
    foreach ($item in @(Get-Item -LiteralPath $Path -Force) + @(Get-ChildItem -LiteralPath $Path -Recurse -Force -ErrorAction SilentlyContinue)) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "$Label contains a reparse point: $($item.FullName)"
        }
    }
}

function Reset-PathInside {
    param([string]$Path, [string]$Root)
    $rootPrefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + '\'
    $full = [IO.Path]::GetFullPath($Path).TrimEnd('\', '/')
    if (-not $full.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to remove path outside root: $full"
    }
    if (Test-Path -LiteralPath $full) {
        Remove-Item -LiteralPath $full -Recurse -Force
    }
}

function Get-SourceFingerprint {
    param(
        [string[]]$Paths,
        [string[]]$Tokens = @()
    )
    $files = New-Object System.Collections.Generic.List[System.IO.FileInfo]
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($inputPath in $Paths) {
        $item = Get-Item -LiteralPath $inputPath -Force -ErrorAction Stop
        if ($item.PSIsContainer) {
            $candidates = Get-ChildItem -LiteralPath $item.FullName -Recurse -File -Force
        } else {
            $candidates = @($item)
        }
        foreach ($file in $candidates) {
            # Match ignored segments only below the worktree root: a worktree that itself lives
            # under an \out\ directory must still have its sources fingerprinted.
            $relativeToRoot = if ($file.FullName.StartsWith($script:WorktreeFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
                $file.FullName.Substring($script:WorktreeFull.Length + 1)
            } else {
                $file.FullName
            }
            if ($relativeToRoot -match '(^|\\)(build|out|\.git|__pycache__)(\\|$)') { continue }
            if ($file.Extension -in '.pyc', '.pyo') { continue }
            if ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Source tree contains a reparse point: $($file.FullName)"
            }
            if ($seen.Add($file.FullName)) { $files.Add($file) }
        }
    }

    $sha = [Security.Cryptography.SHA256]::Create()
    $stream = New-Object System.IO.MemoryStream
    try {
        foreach ($token in $Tokens) {
            $bytes = $utf8NoBom.GetBytes("token:$token`n")
            $stream.Write($bytes, 0, $bytes.Length)
        }
        foreach ($file in ($files | Sort-Object FullName)) {
            $relative = $file.FullName
            if ($relative.StartsWith($script:WorktreeFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
                $relative = $relative.Substring($script:WorktreeFull.Length + 1)
            }
            $header = $utf8NoBom.GetBytes("file:$($relative.Replace('\', '/').ToLowerInvariant())`0$($file.Length)`0")
            $stream.Write($header, 0, $header.Length)
            $bytes = [IO.File]::ReadAllBytes($file.FullName)
            $stream.Write($bytes, 0, $bytes.Length)
        }
        $digest = $sha.ComputeHash($stream.ToArray())
        return ([BitConverter]::ToString($digest)).Replace('-', '').ToLowerInvariant()
    } finally {
        $stream.Dispose()
        $sha.Dispose()
    }
}

function Test-CacheMarker {
    param(
        [string]$MarkerPath,
        [string]$Fingerprint,
        [string]$Root,
        [string[]]$RequiredFiles
    )
    if (-not (Test-Path -LiteralPath $MarkerPath -PathType Leaf)) { return $false }
    try {
        $marker = Get-Content -LiteralPath $MarkerPath -Raw -Encoding UTF8 | ConvertFrom-Json
    } catch {
        return $false
    }
    if ($marker.fingerprint -ne $Fingerprint) { return $false }
    if (-not $RequiredFiles -or $RequiredFiles.Count -eq 0) { return $false }

    $rootPrefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + '\'
    $seenRequired = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in @($marker.files)) {
        if (-not $entry.path -or -not $entry.sha256) { return $false }
        $full = [IO.Path]::GetFullPath((Join-Path $Root $entry.path))
        if (-not $full.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) { return $false }
        if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { return $false }
        if ((Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
            return $false
        }
        [void]$seenRequired.Add($full)
    }
    foreach ($required in $RequiredFiles) {
        if (-not (Test-Path -LiteralPath $required -PathType Leaf)) { return $false }
        if (-not $seenRequired.Contains([IO.Path]::GetFullPath($required))) { return $false }
    }
    return $true
}

function Write-CacheMarker {
    param(
        [string]$MarkerPath,
        [string]$Fingerprint,
        [string]$Root,
        [string[]]$Files
    )
    $rows = @()
    foreach ($file in ($Files | Sort-Object -Unique)) {
        $full = [IO.Path]::GetFullPath($file)
        $relative = $full.Substring($Root.Length + 1).Replace('\', '/')
        $rows += [pscustomobject]@{
            path = $relative
            sha256 = (Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash.ToLowerInvariant()
        }
    }
    $marker = [pscustomobject]@{
        fingerprint = $Fingerprint
        files = @($rows)
    }
    New-Item -ItemType Directory -Path (Split-Path -Parent $MarkerPath) -Force | Out-Null
    [IO.File]::WriteAllText($MarkerPath, ($marker | ConvertTo-Json -Depth 4) + "`n", $utf8NoBom)
}

function Invoke-NativeLogged {
    param(
        [string]$Name,
        [string]$Exe,
        [string[]]$Arguments,
        [string]$LogPath,
        [string]$Cwd = $null
    )
    $oldEap = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $code = 1
    try {
        if ($Cwd) { Push-Location -LiteralPath $Cwd }
        try {
            & $Exe @Arguments *> $LogPath
            $code = $LASTEXITCODE
            if ($null -eq $code) { $code = 0 }
        } finally {
            if ($Cwd) { Pop-Location }
        }
    } catch {
        Add-Content -LiteralPath $LogPath -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
        $code = 1
    } finally {
        $ErrorActionPreference = $oldEap
    }
    if ($code -ne 0) {
        if (Test-Path -LiteralPath $LogPath -PathType Leaf) {
            Get-Content -LiteralPath $LogPath -Tail 60
        }
        throw "$Name failed with exit code $code; log: $LogPath"
    }
}

function Get-ToolchainToken {
    $parts = @()
    foreach ($tool in @('FENESTRA_CLANG', 'FENESTRA_LLD')) {
        $path = [Environment]::GetEnvironmentVariable($tool)
        if ($path -and (Test-Path -LiteralPath $path -PathType Leaf)) {
            $item = Get-Item -LiteralPath $path
            $parts += "$tool=$($item.Length):$($item.LastWriteTimeUtc.Ticks)"
        } else {
            $parts += "$tool=missing"
        }
    }
    foreach ($toolName in @('llvm-nm.exe', 'llvm-objcopy.exe')) {
        $candidate = Join-Path $MingwBin $toolName
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            $item = Get-Item -LiteralPath $candidate
            $parts += "$toolName=$($item.Length):$($item.LastWriteTimeUtc.Ticks)"
        }
    }
    return ($parts -join ';')
}

function Get-FeatureCatalogLines {
    param([string]$Root)
    $sourcePath = Join-Path $Root 'core\extension_gate\z63_feature_catalog.c'
    $headerPath = Join-Path $Root 'core\extension_gate\z63_feature_catalog.h'
    if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) { throw "Missing feature catalog: $sourcePath" }
    if (-not (Test-Path -LiteralPath $headerPath -PathType Leaf)) { throw "Missing feature catalog header: $headerPath" }

    $source = [IO.File]::ReadAllText($sourcePath)
    $header = [IO.File]::ReadAllText($headerPath)
    $countMatch = [regex]::Match($header, '#define\s+Z63_FEATURE_CATALOG_COUNT\s+(\d+)u')
    if (-not $countMatch.Success) { throw "Cannot read Z63_FEATURE_CATALOG_COUNT from $headerPath" }
    $expected = [int]$countMatch.Groups[1].Value

    # Parse one initializer at a time: entries using MENU_AREA_NONE have a
    # different trailing-field layout. Keep the exact count and duplicate checks.
    $blockPattern = '(?ms)\{\s*Z63_FEATURE_[A-Z0-9_]+\s*,.*?\n\s*\}'
    $catalogMatches = New-Object System.Collections.Generic.List[object]
    foreach ($block in [regex]::Matches($source, $blockPattern)) {
        $entry = [regex]::Match($block.Value, '(?ms)\{\s*Z63_FEATURE_[A-Z0-9_]+\s*,\s*"([^"]+)".*?Z63_EXT_KIND_[A-Z0-9_]+\s*,\s*(.*?)\s*,\s*Z63_MENU_AREA_[A-Z0-9_]+')
        if ($entry.Success) { [void]$catalogMatches.Add($entry) }
    }
    if ($catalogMatches.Count -ne $expected) {
        throw "Feature catalog parse found $($catalogMatches.Count) entries, expected $expected in $sourcePath"
    }

    $lines = New-Object System.Collections.Generic.List[string]
    $ids = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    foreach ($match in $catalogMatches) {
        $id = $match.Groups[1].Value
        $flags = $match.Groups[2].Value
        if (-not $ids.Add($id)) { throw "Duplicate feature catalog id: $id" }
        if ($flags -match '\bZ63_EXT_FLAG_HIDDEN\b') {
            $state = 'hidden'
        } elseif ($flags -match '\bZ63_EXT_FLAG_DEFAULT_OFF\b') {
            $state = 'default-off'
        } else {
            $state = 'default-on'
        }
        $lines.Add("$id`t$state")
    }
    return $lines.ToArray()
}

$script:WorktreeFull = Get-ExistingDirectory -Path $Worktree -Label 'Worktree'
Assert-NotCardDrive -Path $script:WorktreeFull -Label 'Worktree'

$Python = Join-Path $env:LOCALAPPDATA 'Programs\Python\Python312\python.exe'
# Host layout comes from the environment; nothing workstation-specific is baked in.
$MingwBin = if ($env:FENESTRA_LLVM_BIN) { $env:FENESTRA_LLVM_BIN } else { throw 'Set FENESTRA_LLVM_BIN to the clang/ld.lld/llvm-* bin directory.' }
$StockEg = $env:FENESTRA_Z63_ORIGINAL
if (-not $StockEg) { throw 'Set FENESTRA_Z63_ORIGINAL to the local stock firmware image used for the port.' }

# Keep the same toolchain PATH and firmware environment as tools\w1-verify.ps1.
$env:PATH = (@((Split-Path -Parent $Python), $MingwBin, $env:PATH) |
    Where-Object { $_ -and $_.Trim() }) -join ';'
$env:FENESTRA_CLANG = Join-Path $MingwBin 'clang.exe'
$env:FENESTRA_LLD = Join-Path $MingwBin 'ld.lld.exe'
$env:FENESTRA_Z63_ORIGINAL = $StockEg
$env:Z63_STOCK_EG_201 = $StockEg
$env:Z63_STOCK_EG = $StockEg
$env:PYTHONUTF8 = '1'
if (-not $env:PYTHONIOENCODING) { $env:PYTHONIOENCODING = 'utf-8' }
$env:FENESTRA_JOBS = [string]$Jobs
$zflashHost = $env:ZFLASHCORE_HOST
if ($zflashHost -and (Test-Path -LiteralPath $zflashHost -PathType Leaf)) { $env:ZFLASHCORE_HOST = $zflashHost }

foreach ($required in @(
    @{ Path = $Python; Label = 'Python 3.12' },
    @{ Path = $env:FENESTRA_CLANG; Label = 'clang' },
    @{ Path = $env:FENESTRA_LLD; Label = 'ld.lld' },
    @{ Path = (Join-Path $MingwBin 'llvm-nm.exe'); Label = 'llvm-nm' },
    @{ Path = (Join-Path $MingwBin 'llvm-objcopy.exe'); Label = 'llvm-objcopy' },
    @{ Path = $StockEg; Label = 'stock firmware image (FENESTRA_Z63_ORIGINAL)' },
    @{ Path = (Join-Path $script:WorktreeFull 'fenestra.py'); Label = 'fenestra.py' },
    @{ Path = (Join-Path $script:WorktreeFull 'wlm-src\build_wlm.py'); Label = 'wlm-src\build_wlm.py' }
)) {
    if (-not (Test-Path -LiteralPath $required.Path -PathType Leaf)) {
        throw "Missing $($required.Label): $($required.Path)"
    }
}

$hifCandidates = New-Object System.Collections.Generic.List[string]
if ($env:FENESTRA_W1_HIF) { $hifCandidates.Add($env:FENESTRA_W1_HIF) }
$hifCandidates.Add((Join-Path $script:WorktreeFull 'out\c201-integrated-20261219\FENESTRA\FONTS\ZH_CN.HIF'))
$hifCandidates.Add((Join-Path $script:WorktreeFull 'fonts\ZH_CN.HIF'))
$hifCandidates.Add((Join-Path $script:WorktreeFull 'out\fonts\ZH_CN.HIF'))
$ResolvedHif = $null
foreach ($candidate in $hifCandidates) {
    if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Leaf)) {
        $ResolvedHif = (Get-Item -LiteralPath $candidate).FullName
        break
    }
}
if (-not $ResolvedHif) { throw 'Cannot find FONTS\ZH_CN.HIF; set FENESTRA_W1_HIF to the MiSans HIF path.' }
$env:FENESTRA_W1_HIF = $ResolvedHif

$lutsFull = $null
if ($Luts) {
    $lutsFull = Get-ExistingDirectory -Path $Luts -Label 'Luts'
    Assert-NotCardDrive -Path $lutsFull -Label 'Luts'
    Assert-NoReparse -Path $lutsFull -Label 'Luts'
    if (@(Get-ChildItem -LiteralPath $lutsFull -Recurse -File -Force).Count -eq 0) {
        throw "LUTS directory contains no files: $lutsFull"
    }
}

if (-not $Out) { $Out = Join-Path $script:WorktreeFull 'out\card-pkg' }
$OutFull = Get-FullOutputPath -Path $Out
Assert-NotCardDrive -Path $OutFull -Label 'Output'
$driveRoot = [IO.Path]::GetPathRoot($OutFull).TrimEnd('\', '/')
if ($OutFull.TrimEnd('\', '/') -ieq $driveRoot) { throw "Refusing to use a drive root as output: $OutFull" }
if ($OutFull -ieq $script:WorktreeFull) { throw "Refusing to use the worktree root as output: $OutFull" }
if ($script:WorktreeFull.StartsWith($OutFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw "Output directory contains the worktree: $OutFull"
}
$buildRoot = Join-Path $script:WorktreeFull 'build\card-pkg'
$buildRoot = [IO.Path]::GetFullPath($buildRoot)
if ($OutFull -ieq $buildRoot -or $OutFull.StartsWith($buildRoot + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw "Output directory must not overlap the incremental build cache: $OutFull"
}
if (Test-Path -LiteralPath $OutFull) {
    Assert-NoReparse -Path $OutFull -Label 'Output'
}

$cacheDir = Join-Path $buildRoot 'cache'
$logDir = Join-Path $buildRoot 'logs'
New-Item -ItemType Directory -Path $cacheDir, $logDir -Force | Out-Null

$pluginOverrides = @{}
foreach ($dir in $PluginDir) {
    $pluginFull = Get-ExistingDirectory -Path $dir -Label 'PluginDir'
    Assert-NotCardDrive -Path $pluginFull -Label 'PluginDir'
    $manifestPath = Join-Path $pluginFull 'plugin.json'
    if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
        throw "PluginDir lacks plugin.json: $pluginFull"
    }
    $manifest = [IO.File]::ReadAllText($manifestPath, [Text.Encoding]::UTF8) | ConvertFrom-Json
    if ($manifest.schema -ne 'm6ga.plugin/v1' -or -not $manifest.id -or
        $manifest.id -notmatch '^[a-z0-9_]+$') {
        throw "Invalid plugin manifest: $manifestPath"
    }
    if ($pluginOverrides.ContainsKey([string]$manifest.id)) {
        throw "Duplicate PluginDir for $($manifest.id)"
    }
    $pluginOverrides[[string]$manifest.id] = @{ Path = $pluginFull; Manifest = $manifest }
}
# A plugin that hooks firmware ships hooks.json (m6ga.hooks/v1) beside
# plugin.json.  The Port build reads the list through this variable; the
# file is validated against the stock image there and never enters the card.
$hookManifests = @()
foreach ($id in @($pluginOverrides.Keys | Sort-Object)) {
    $hooksFile = Join-Path $pluginOverrides[$id].Path 'hooks.json'
    if (Test-Path -LiteralPath $hooksFile -PathType Leaf) {
        $hooksOwner = ([IO.File]::ReadAllText($hooksFile, [Text.Encoding]::UTF8) | ConvertFrom-Json).owner
        if ([string]$hooksOwner -ne [string]$id) {
            throw "hooks.json owner must equal plugin.json id: $hooksFile"
        }
        $hookManifests += $hooksFile
    }
}
$env:FENESTRA_Z63_HOOK_MANIFESTS = $hookManifests -join ';'

$scriptFingerprint = (Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant()
$toolchainToken = Get-ToolchainToken
$coreDir = Join-Path $buildRoot 'core'
$externalCore = $false
if ($CoreInput) {
    $coreDir = Get-ExistingDirectory -Path $CoreInput -Label 'CoreInput'
    $externalCore = $true
}
$portDir = Join-Path $buildRoot 'port'
$wlmDir = Join-Path $buildRoot 'wlm'
$wlmFen = Join-Path $wlmDir 'FENESTRA'
$debugBridgeOut = Join-Path $buildRoot 'debug_bridge.tmp'

$coreFp = Get-SourceFingerprint -Paths @(
    (Join-Path $script:WorktreeFull 'include'),
    (Join-Path $script:WorktreeFull 'src'),
    (Join-Path $script:WorktreeFull 'core'),
    (Join-Path $script:WorktreeFull 'host'),
    (Join-Path $script:WorktreeFull 'fenestra.py')
) -Tokens @("script=$scriptFingerprint", "toolchain=$toolchainToken")
$coreRequired = @(
    (Join-Path $coreDir 'FENESTRA\BOOT.BIN'),
    (Join-Path $coreDir 'core.json'),
    (Join-Path $coreDir 'main.bin'),
    (Join-Path $coreDir 'main.elf')
)

$buildWatch = [Diagnostics.Stopwatch]::StartNew()
if ($externalCore) {
    foreach ($relative in @('FENESTRA\BOOT.BIN', 'core.json', 'main.bin', 'main.elf')) {
        $candidate = Join-Path $coreDir $relative
        if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            throw "CoreDir lacks required card-core output: $candidate"
        }
    }
    Write-Host "[card-pkg] card-core reuse $coreDir"
} elseif (Test-CacheMarker -MarkerPath (Join-Path $cacheDir 'core.json') -Fingerprint $coreFp -Root $buildRoot -RequiredFiles $coreRequired) {
    Write-Host "[card-pkg] card-core cache hit"
} else {
    Write-Host "[card-pkg] card-core (-j $Jobs)"
    Invoke-NativeLogged -Name 'card-core' -Exe $Python -Arguments @(
        '-B', (Join-Path $script:WorktreeFull 'fenestra.py'),
        'card-core', '--output', $coreDir, '--overwrite'
    ) -LogPath (Join-Path $logDir 'card-core.log')
    foreach ($file in $coreRequired) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "card-core did not produce $file" }
    }
    Write-CacheMarker -MarkerPath (Join-Path $cacheDir 'core.json') -Fingerprint $coreFp -Root $buildRoot -Files (
        @(Get-ChildItem -LiteralPath $coreDir -Recurse -File -Force | ForEach-Object { $_.FullName })
    )
}

$coreBootSha = (Get-FileHash -LiteralPath (Join-Path $coreDir 'FENESTRA\BOOT.BIN') -Algorithm SHA256).Hash.ToLowerInvariant()
$stockEgSha = (Get-FileHash -LiteralPath $StockEg -Algorithm SHA256).Hash.ToLowerInvariant()
$portEnvToken = 'BOOT_GUARD=' + $env:FENESTRA_Z63_BOOT_GUARD +
    ';ROUTE_B=' + $env:FENESTRA_Z63_ROUTE_B +
    ';ROUTE_SKIP=' + $env:FX_ROUTE_SKIP +
    ';ROUTE_KEEP=' + $env:FENESTRA_Z63_ROUTE_KEEP +
    ';DISPATCH_PASSTHROUGH=' + $env:FENESTRA_Z63_DISPATCH_PASSTHROUGH +
    ';NO_CODE_ALIAS=' + $env:FX_Z63_NO_CODE_ALIAS +
    ';CARD_PACE=' + $env:FENESTRA_CARD_TEST_PACE_MS +
    ';HOOKS=' + (($hookManifests | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant() }) -join ',')
$portFp = Get-SourceFingerprint -Paths @(
    (Join-Path $script:WorktreeFull 'include'),
    (Join-Path $script:WorktreeFull 'src'),
    (Join-Path $script:WorktreeFull 'core'),
    (Join-Path $script:WorktreeFull 'host'),
    (Join-Path $script:WorktreeFull 'fenestra.py')
) -Tokens @(
    "script=$scriptFingerprint",
    "toolchain=$toolchainToken",
    "core_boot=$coreBootSha",
    "stock_eg=$stockEgSha",
    "port_env=$portEnvToken"
)
$portRequired = @(
    (Join-Path $portDir 'FENESTRA\PORTS\P_236BBD.BIN'),
    (Join-Path $portDir 'build.json')
)
if (Test-CacheMarker -MarkerPath (Join-Path $cacheDir 'port.json') -Fingerprint $portFp -Root $buildRoot -RequiredFiles $portRequired) {
    Write-Host "[card-pkg] card-port cache hit"
} else {
    Write-Host "[card-pkg] card-port (-j $Jobs)"
    Invoke-NativeLogged -Name 'card-port' -Exe $Python -Arguments @(
        '-B', (Join-Path $script:WorktreeFull 'fenestra.py'),
        'card-port', '--target', 'z63-c201', '--firmware', $StockEg,
        '--core', $coreDir, '--output', $portDir, '--overwrite'
    ) -LogPath (Join-Path $logDir 'card-port.log')
    foreach ($file in $portRequired) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "card-port did not produce $file" }
    }
    Write-CacheMarker -MarkerPath (Join-Path $cacheDir 'port.json') -Fingerprint $portFp -Root $buildRoot -Files (
        @(Get-ChildItem -LiteralPath $portDir -Recurse -File -Force | ForEach-Object { $_.FullName })
    )
}

if ($WlmIds.Count -gt 0) {
    if ($WlmIds.Count -gt 8) { throw "A QEMU test card may contain at most 8 WLM plugins" }
    $wlmIds = @($WlmIds | ForEach-Object { ([string]$_).Trim().ToLowerInvariant() } | Sort-Object -Unique)
    foreach ($id in $wlmIds) {
        if ($id -notmatch '^[a-z0-9_]+$') { throw "Invalid WLM id: $id" }
    }
} else {
    $wlmIds = @(
        'debug_bridge', 'false_color',
        'photo_presets', 'raw_quality', 'video_color_lut'
    )
    foreach ($id in @($pluginOverrides.Keys | Sort-Object)) {
        if ($wlmIds -notcontains $id) { $wlmIds += $id }
    }
}
foreach ($id in $wlmIds) {
    if ($pluginOverrides.ContainsKey($id) -or
        @('debug_bridge', 'false_color',
          'photo_presets', 'raw_quality', 'video_color_lut') -contains $id) {
        continue
    }
    throw "Unknown WLM id: $id"
}
# Check every Port FX_Z63_CB_* callback has its responder plugin packaged
# when building a full card package (warn by default so heap-constrained packages
# can omit optional plugins; pass -StrictCallbacks in future if hard-fail is desired).
if ($WlmIds.Count -eq 0) {
    $cbMap = [ordered]@{
        'FX_Z63_CB_ZH_FONT'  = 'zh_font'
        'FX_Z63_CB_AI_MODEL' = 'ai_model_switch'
        'FX_Z63_CB_FN3'      = 'fn3'
    }
    $portSrcDir = Join-Path $script:WorktreeFull 'src\platform\z63_c201'
    $portFiles = Get-ChildItem -LiteralPath $portSrcDir -Recurse -File -Filter '*.c'
    foreach ($cb in $cbMap.Keys) {
        $reqPlugin = $cbMap[$cb]
        $hit = Select-String -Path $portFiles.FullName -Pattern ('fx_z63_callback_call\s*\(\s*' + [regex]::Escape($cb) + '\b') -SimpleMatch:$false | Select-Object -First 1
        if ($hit -and ($wlmIds -notcontains $reqPlugin)) {
            Write-Warning "Port calls $cb ($($hit.Filename):$($hit.LineNumber)) but responder plugin '$reqPlugin' is missing from package. Pass -PluginDir for '$reqPlugin' when heap allows."
        }
    }
}
$wlmFp = Get-SourceFingerprint -Paths (@(
    (Join-Path $script:WorktreeFull 'include'),
    (Join-Path $script:WorktreeFull 'src'),
    (Join-Path $script:WorktreeFull 'host'),
    (Join-Path $script:WorktreeFull 'wlm-src'),
    (Join-Path $script:WorktreeFull 'modules'),
    (Join-Path $script:WorktreeFull 'fenestra.py')
) + @($pluginOverrides.Values | ForEach-Object { $_.Path })) -Tokens @(
    "script=$scriptFingerprint", "toolchain=$toolchainToken",
    "wlm_ids=$($wlmIds -join ',')")
$wlmRequired = @()
foreach ($id in $wlmIds) {
    $wlmRequired += (Join-Path $wlmFen ($id + '.wlm'))
    $wlmRequired += (Join-Path $wlmFen ($id + '.manifest.json'))
}
if (Test-CacheMarker -MarkerPath (Join-Path $cacheDir 'wlm.json') -Fingerprint $wlmFp -Root $buildRoot -RequiredFiles $wlmRequired) {
    Write-Host "[card-pkg] $($wlmIds.Count) WLM cache hit"
} else {
    Write-Host "[card-pkg] $($wlmIds.Count) WLM (-j $Jobs)"
    Reset-PathInside -Path $wlmDir -Root $buildRoot
    New-Item -ItemType Directory -Path $wlmFen -Force | Out-Null

    $legacyIds = @($wlmIds | Where-Object { -not $pluginOverrides.ContainsKey($_) })
    if ($legacyIds.Count -gt 0) {
        Invoke-NativeLogged -Name 'localized legacy WLM modules' -Exe $Python -Arguments @(
            '-B', (Join-Path $script:WorktreeFull 'wlm-src\build_wlm.py'),
            '--fenestra-sdk', $script:WorktreeFull,
            '--python', $Python,
            '--output-dir', $wlmFen
        ) -LogPath (Join-Path $logDir 'wlm-14.log')
    }

    if ($legacyIds -contains 'debug_bridge') {
        $debugSource = Join-Path $script:WorktreeFull 'modules\debug_bridge\module.c'
        if (-not (Test-Path -LiteralPath $debugSource -PathType Leaf)) {
            throw "Missing debug_bridge module source: $debugSource"
        }
        Reset-PathInside -Path $debugBridgeOut -Root $buildRoot
        Invoke-NativeLogged -Name 'debug_bridge WLM' -Exe $Python -Arguments @(
            '-B', (Join-Path $script:WorktreeFull 'fenestra.py'),
            'module', $debugSource,
            '--id', 'debug_bridge', '--portable', '--required', '0x310000',
            '--emit-manifest', '--output-dir', $debugBridgeOut, '--overwrite'
        ) -LogPath (Join-Path $logDir 'wlm-debug-bridge.log')
        foreach ($name in @('debug_bridge.wlm', 'debug_bridge.manifest.json')) {
            $sourceFile = Join-Path $debugBridgeOut $name
            if (-not (Test-Path -LiteralPath $sourceFile -PathType Leaf)) {
                throw "debug_bridge build did not produce $sourceFile"
            }
            Copy-Item -LiteralPath $sourceFile -Destination (Join-Path $wlmFen $name) -Force
        }
        Reset-PathInside -Path $debugBridgeOut -Root $buildRoot
    }

    foreach ($id in @($pluginOverrides.Keys | Sort-Object)) {
        if ($wlmIds -notcontains $id) { continue }
        $override = $pluginOverrides[$id]
        $manifest = $override.Manifest
        $pluginPath = $override.Path
        $entry = Join-Path $pluginPath ([string]$manifest.entry)
        if (-not (Test-Path -LiteralPath $entry -PathType Leaf)) {
            throw "Plugin $id entry not found: $entry"
        }
        $overrideDir = Join-Path $buildRoot ("plugins\" + $id)
        Reset-PathInside -Path $overrideDir -Root $buildRoot
        New-Item -ItemType Directory -Path $overrideDir -Force | Out-Null
        $moduleArgs = @(
            '-B', (Join-Path $script:WorktreeFull 'fenestra.py'), 'module', $entry,
            '--id', $id, '--version', [string]$manifest.version, '--portable',
            '--required', [string]$manifest.required, '--optional', [string]$manifest.optional,
            '--optimize', '2', '--emit-manifest', '--output-dir', $overrideDir, '--overwrite'
        )
        if ($manifest.feature_id) { $moduleArgs += @('--feature-id', [string]$manifest.feature_id) }
        foreach ($inc in @($manifest.includes)) {
            if ($inc) { $moduleArgs += @('--include-dir', (Join-Path $pluginPath ([string]$inc))) }
        }
        if ($id -eq 'fn3') {
            $generated = Join-Path $overrideDir 'generated'
            New-Item -ItemType Directory -Path $generated -Force | Out-Null
            Invoke-NativeLogged -Name 'fn3 layout generation' -Exe $Python -Arguments @(
                '-B', (Join-Path $script:WorktreeFull 'host\z63_fn3_layout.py'),
                $StockEg, (Join-Path $generated 'fn3_layout.h')
            ) -LogPath (Join-Path $logDir 'plugin-fn3-layout.log')
            $moduleArgs += @('--include-dir', $generated)
        }
        if ($id -eq 'ai_model_switch') {
            $generated = Join-Path $overrideDir 'generated'
            New-Item -ItemType Directory -Path $generated -Force | Out-Null
            Invoke-NativeLogged -Name 'AI model layout generation' -Exe $Python -Arguments @(
                '-B', (Join-Path $script:WorktreeFull 'host\z63_ai_layout.py'),
                (Join-Path $generated 'ai_models_layout.h')
            ) -LogPath (Join-Path $logDir 'plugin-ai-model-layout.log')
            $moduleArgs += @('--include-dir', $generated)
        }
        foreach ($src in @($manifest.sources)) {
            if ($src) { $moduleArgs += @('--source', (Join-Path $pluginPath ([string]$src))) }
        }
        foreach ($svc in @($manifest.requires)) {
            if ($id -eq 'fn3' -and ([string]$svc).StartsWith('service:')) {
                $moduleArgs += @('--requires', [string]$svc)
            } else {
                $moduleArgs += @('--requires', ('service:' + [string]$svc))
            }
        }
        foreach ($svc in @($manifest.provides)) {
            $moduleArgs += @('--provides', [string]$svc)
        }
        Invoke-NativeLogged -Name "plugin $id" -Exe $Python -Arguments $moduleArgs `
            -LogPath (Join-Path $logDir ("plugin-" + $id + '.log'))
        $builtWlm = Join-Path $overrideDir ($id + '.wlm')
        $builtManifest = Join-Path $overrideDir ($id + '.manifest.json')
        if (-not (Test-Path -LiteralPath $builtWlm -PathType Leaf) -or
            -not (Test-Path -LiteralPath $builtManifest -PathType Leaf)) {
            throw "Plugin $id build did not produce .wlm and manifest"
        }
        $doc = [IO.File]::ReadAllText($builtManifest, [Text.Encoding]::UTF8) | ConvertFrom-Json
        if ($manifest.switch) { $doc | Add-Member -NotePropertyName switch -NotePropertyValue $manifest.switch -Force }
        if ($manifest.menu) { $doc | Add-Member -NotePropertyName menu -NotePropertyValue $manifest.menu -Force }
        if ($null -ne $manifest.always_keep) { $doc | Add-Member -NotePropertyName always_keep -NotePropertyValue ([bool]$manifest.always_keep) -Force }
        [IO.File]::WriteAllText($builtManifest, ($doc | ConvertTo-Json -Depth 20) + "`n", $utf8NoBom)
        Copy-Item -LiteralPath $builtWlm -Destination (Join-Path $wlmFen ($id + '.wlm')) -Force
        Copy-Item -LiteralPath $builtManifest -Destination (Join-Path $wlmFen ($id + '.manifest.json')) -Force
        Reset-PathInside -Path $overrideDir -Root $buildRoot
    }

    foreach ($file in $wlmRequired) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "WLM build did not produce $file" }
    }
    Write-CacheMarker -MarkerPath (Join-Path $cacheDir 'wlm.json') -Fingerprint $wlmFp -Root $buildRoot -Files (
        @(Get-ChildItem -LiteralPath $wlmDir -Recurse -File -Force | ForEach-Object { $_.FullName })
    )
}
$buildWatch.Stop()

$packageWatch = [Diagnostics.Stopwatch]::StartNew()
if (Test-Path -LiteralPath $OutFull) {
    Remove-Item -LiteralPath $OutFull -Recurse -Force
}
$outFen = Join-Path $OutFull 'FENESTRA'
New-Item -ItemType Directory -Path (Join-Path $outFen 'PORTS') -Force | Out-Null

Copy-Item -LiteralPath (Join-Path $coreDir 'FENESTRA\BOOT.BIN') -Destination (Join-Path $outFen 'BOOT.BIN') -Force
foreach ($item in Get-ChildItem -LiteralPath (Join-Path $portDir 'FENESTRA\PORTS') -Force) {
    Copy-Item -LiteralPath $item.FullName -Destination (Join-Path $outFen 'PORTS') -Recurse -Force
}
$wlmCardNames = @{}
$usedCardNames = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
foreach ($id in $wlmIds) {
    $cardName = [string]$id
    if ($WlmIds.Count -gt 0 -and $cardName -notmatch '^[a-z0-9_-]{1,8}$') {
        $stem = ($cardName.ToLowerInvariant() -replace '[^a-z0-9]', '')
        if ($stem.Length -gt 8) { $stem = $stem.Substring(0, 8) }
        if (-not $stem) { $stem = 'wlm' }
        $candidate = $stem
        $suffix = 1
        while ($usedCardNames.Contains($candidate)) {
            $tail = [string]$suffix
            $prefixLen = [Math]::Max(1, 8 - $tail.Length)
            $candidate = $stem.Substring(0, [Math]::Min($stem.Length, $prefixLen)) + $tail
            $suffix++
        }
        $cardName = $candidate
    }
    [void]$usedCardNames.Add($cardName)
    $wlmCardNames[$id] = $cardName
    Copy-Item -LiteralPath (Join-Path $wlmFen ($id + '.wlm')) `
        -Destination (Join-Path $outFen ($cardName + '.wlm')) -Force
    $manifestSource = Join-Path $wlmFen ($id + '.manifest.json')
    $manifestDoc = [IO.File]::ReadAllText($manifestSource, [Text.Encoding]::UTF8) | ConvertFrom-Json
    $manifestDoc.package_id = $cardName
    $manifestDoc.file = $cardName + '.wlm'
    if ($pluginOverrides.ContainsKey([string]$id) -and $pluginOverrides[[string]$id].Manifest.switch) {
        $manifestDoc | Add-Member -NotePropertyName switch -NotePropertyValue $pluginOverrides[[string]$id].Manifest.switch -Force
    }
    if ($pluginOverrides.ContainsKey([string]$id) -and $pluginOverrides[[string]$id].Manifest.menu) {
        $manifestDoc | Add-Member -NotePropertyName menu -NotePropertyValue $pluginOverrides[[string]$id].Manifest.menu -Force
    }
    if ($pluginOverrides.ContainsKey([string]$id) -and $null -ne $pluginOverrides[[string]$id].Manifest.always_keep) {
        $manifestDoc | Add-Member -NotePropertyName always_keep -NotePropertyValue ([bool]$pluginOverrides[[string]$id].Manifest.always_keep) -Force
    }
    [IO.File]::WriteAllText((Join-Path $outFen ($cardName + '.manifest.json')),
        ($manifestDoc | ConvertTo-Json -Depth 20) + "`n", $utf8NoBom)
}
if (-not $NoBootPkg -and $wlmIds.Count -gt 0) {
    $bootPkgTool = Join-Path $script:WorktreeFull 'tools\make-boot-package.py'
    if (Test-Path -LiteralPath $bootPkgTool -PathType Leaf) {
        Invoke-NativeLogged -Name 'boot package' -Exe $Python -Arguments @(
            '-B', $bootPkgTool, '--dir', $outFen, '--first', 'cfgmenu,dbgbrdg', '--font', $ResolvedHif
        ) -LogPath (Join-Path $logDir 'boot-package.log')
    }
}
if (-not (Test-Path -LiteralPath (Join-Path $outFen 'BOOTPKG.BIN') -PathType Leaf)) {
    New-Item -ItemType Directory -Path (Join-Path $outFen 'FONTS') -Force | Out-Null
    Copy-Item -LiteralPath $ResolvedHif -Destination (Join-Path $outFen 'FONTS\ZH_CN.HIF') -Force
}
# Fn3 is opt-in. A valid assignment record is written by the camera after the
# user enables the feature and chooses a function from the native menu.
[IO.File]::WriteAllBytes((Join-Path $outFen 'FN3.CFG'), [byte[]][char]'0')

if ($lutsFull) {
    $outLuts = Join-Path $outFen 'LUTS'
    New-Item -ItemType Directory -Path $outLuts -Force | Out-Null
    foreach ($item in Get-ChildItem -LiteralPath $lutsFull -Force) {
        Copy-Item -LiteralPath $item.FullName -Destination $outLuts -Recurse -Force
    }
}

$testingSource = Join-Path $script:WorktreeFull 'TESTING.md'
if (-not (Test-Path -LiteralPath $testingSource -PathType Leaf)) {
    throw "Missing TESTING.md in worktree: $testingSource"
}
Copy-Item -LiteralPath $testingSource -Destination (Join-Path $OutFull 'TESTING.md') -Force

$gitHead = (& git -C $script:WorktreeFull rev-parse HEAD 2>$null | Select-Object -First 1)
if (-not $gitHead) { $gitHead = 'unknown' }
$featureLines = New-Object System.Collections.Generic.List[string]
$featureLines.Add("# Generated from core/extension_gate/z63_feature_catalog.c @ $gitHead")
$featureLines.Add("id`tstate")
foreach ($line in (Get-FeatureCatalogLines -Root $script:WorktreeFull)) { $featureLines.Add($line) }
[IO.File]::WriteAllText((Join-Path $OutFull 'FEATURES.txt'), ($featureLines -join "`n") + "`n", $utf8NoBom)

$sumLines = New-Object System.Collections.Generic.List[string]
$outPrefix = [IO.Path]::GetFullPath($OutFull).TrimEnd('\', '/') + '\'
foreach ($file in (Get-ChildItem -LiteralPath $OutFull -Recurse -File -Force | Sort-Object FullName)) {
    $relative = $file.FullName.Substring($outPrefix.Length).Replace('\', '/')
    $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $sumLines.Add("$hash  $relative")
}
[IO.File]::WriteAllText((Join-Path $OutFull 'SHA256SUMS.txt'), ($sumLines -join "`n") + "`n", $utf8NoBom)

if (@(Get-ChildItem -LiteralPath $outFen -Filter '*.wlm' -File).Count -ne $wlmIds.Count) {
    throw "Assembled package does not contain $($wlmIds.Count) WLM files under $outFen"
}
$packageWatch.Stop()
$totalWatch.Stop()

Write-Host ("[card-pkg] OK  {0}" -f $OutFull)
Write-Host ("[card-pkg] elapsed={0:N1}s build={1:N1}s package={2:N1}s" -f $totalWatch.Elapsed.TotalSeconds, $buildWatch.Elapsed.TotalSeconds, $packageWatch.Elapsed.TotalSeconds)
