<#
.SYNOPSIS
Unified Z6III C2.01 (cc35389 baseline and worktrees) acceptance runner.
.DESCRIPTION
Runs card-core, card-port, all WLM builds, the full host unittest suite,
check_zh_ui, and one cold QEMU boot (serialized by FENESTRA_QEMU_LOCK, default %TEMP%\fenestra-qemu.lock).
Logs go to <Worktree>\build\w1-verify\ and the last output line is one JSON summary.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Worktree,
    [switch]$SkipQemu,
    [string]$Hif = $env:FENESTRA_W1_HIF,
    [int]$QemuTimeoutSec = 90,
    [int]$LockTimeoutSec = 1800
)

$ErrorActionPreference = 'Continue'
$ProgressPreference = 'SilentlyContinue'

$script:WorktreeFull = [IO.Path]::GetFullPath($Worktree).TrimEnd('\', '/')
if (-not (Test-Path -LiteralPath $script:WorktreeFull -PathType Container)) {
    throw "Worktree not found: $script:WorktreeFull"
}
if ($script:WorktreeFull -match '^[Ee]:') {
    throw "Refusing to operate on drive E: $script:WorktreeFull"
}
$logRoot = Join-Path $script:WorktreeFull 'build\w1-verify'
$logRootFull = [IO.Path]::GetFullPath($logRoot).TrimEnd('\', '/')

$Python = Join-Path $env:LOCALAPPDATA 'Programs\Python\Python312\python.exe'
# Host layout comes from the environment; nothing workstation-specific is baked in.
$MingwBin = if ($env:FENESTRA_LLVM_BIN) { $env:FENESTRA_LLVM_BIN } else { throw 'Set FENESTRA_LLVM_BIN to the clang/ld.lld/llvm-* bin directory.' }
$QemuParitySim = $env:FENESTRA_QEMU_FIXTURES
$QemuPath = $env:FENESTRA_QEMU
$LockPath = if ($env:FENESTRA_QEMU_LOCK) { $env:FENESTRA_QEMU_LOCK } else { Join-Path ([IO.Path]::GetTempPath()) 'fenestra-qemu.lock' }
$FlowScript = if ($QemuParitySim) { Join-Path $QemuParitySim 'scripts\fenestra_flow.py' } else { $null }
$FixturesDir = if ($QemuParitySim) { Join-Path $QemuParitySim 'fixtures\fenestra-c201' } else { $null }
# The stock image is never looked up implicitly: the caller names it explicitly.
$StockEg = $env:FENESTRA_Z63_ORIGINAL
if (-not $StockEg) { throw 'Set FENESTRA_Z63_ORIGINAL to the local stock firmware image used for the port.' }

# Environment: Python 3.12 + LLVM/msys64 first on PATH, plus shared fixtures.
$env:PATH = (@((Split-Path -Parent $Python), $MingwBin, $env:PATH) |
    Where-Object { $_ -and $_.Trim() }) -join ';'
$env:FENESTRA_CLANG = Join-Path $MingwBin 'clang.exe'
$env:FENESTRA_LLD = Join-Path $MingwBin 'ld.lld.exe'
$env:FENESTRA_Z63_ORIGINAL = $StockEg
$env:Z63_STOCK_EG_201 = $StockEg
$env:Z63_STOCK_EG = $StockEg
$env:PYTHONUTF8 = '1'
if (-not $env:PYTHONIOENCODING) { $env:PYTHONIOENCODING = 'utf-8' }
$zflashHost = $env:ZFLASHCORE_HOST
if ($zflashHost -and (Test-Path -LiteralPath $zflashHost -PathType Leaf)) { $env:ZFLASHCORE_HOST = $zflashHost }

# Locate the non-committed MiSans HIF: explicit override first, then shared integration asset.
$hifCandidates = New-Object System.Collections.Generic.List[string]
if ($Hif) { $hifCandidates.Add($Hif) }
$hifCandidates.Add((Join-Path $script:WorktreeFull 'out\c201-integrated-20261219\FENESTRA\FONTS\ZH_CN.HIF'))
$hifCandidates.Add((Join-Path $script:WorktreeFull 'out\fonts\ZH_CN.HIF'))
$ResolvedHif = $null
foreach ($candidate in $hifCandidates) {
    if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Leaf)) {
        $ResolvedHif = [IO.Path]::GetFullPath($candidate)
        break
    }
}
if ($ResolvedHif) { $env:FENESTRA_W1_HIF = $ResolvedHif }

New-Item -ItemType Directory -Path $logRoot -Force | Out-Null

function Invoke-Logged {
    param(
        [Parameter(Mandatory = $true)][string]$Exe,
        [Parameter(Mandatory = $true)][string[]]$ArgList,
        [Parameter(Mandatory = $true)][string]$LogPath,
        [string]$Cwd = $null
    )
    $oldEap = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $code = 1
    try {
        if ($Cwd) { Push-Location -LiteralPath $Cwd }
        try {
            & $Exe @ArgList *> $LogPath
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
    return $code
}

function Reset-PathInside {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Root
    )
    $rootPrefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + '\'
    $full = [IO.Path]::GetFullPath($Path)
    if (-not $full.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to remove path outside root: $full"
    }
    if (Test-Path -LiteralPath $full) {
        Remove-Item -LiteralPath $full -Recurse -Force
    }
}

function Remove-FileInside {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Root
    )
    $rootPrefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + '\'
    $full = [IO.Path]::GetFullPath($Path)
    if (-not $full.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to remove file outside root: $full"
    }
    if (Test-Path -LiteralPath $full -PathType Leaf) {
        Remove-Item -LiteralPath $full -Force -ErrorAction SilentlyContinue
    }
}

function Get-Sha256OrNull {
    param([string]$Path)
    if ($Path -and (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.ToLowerInvariant()
    }
    return $null
}

function Get-FreeTcpPort {
    $listener = New-Object System.Net.Sockets.TcpListener([System.Net.IPAddress]::Loopback, 0)
    $listener.Start()
    try {
        return ([System.Net.IPEndPoint]$listener.LocalEndpoint).Port
    } finally {
        $listener.Stop()
    }
}

function Acquire-QemuLock {
    param([string]$LockFile, [int]$TimeoutSeconds)
    $started = Get-Date
    $token = "w1-verify pid=$PID at=$(Get-Date -Format o)"
    while ($true) {
        try {
            $stream = [IO.File]::Open($LockFile, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::Read)
            try {
                $bytes = [Text.Encoding]::UTF8.GetBytes($token + " worktree=" + $script:WorktreeFull + "`n")
                $stream.Write($bytes, 0, $bytes.Length)
                $stream.Flush()
            } finally {
                $stream.Dispose()
            }
            return @{ Acquired = $true; Token = $token; Waited = [math]::Round(((Get-Date) - $started).TotalSeconds, 1) }
        } catch [System.IO.IOException] {
            if (((Get-Date) - $started).TotalSeconds -ge $TimeoutSeconds) {
                return @{ Acquired = $false; Token = $token; Waited = [math]::Round(((Get-Date) - $started).TotalSeconds, 1) }
            }
            Start-Sleep -Seconds 2
        }
    }
}

function Release-QemuLock {
    param([string]$LockFile, [string]$Token)
    try {
        if (Test-Path -LiteralPath $LockFile -PathType Leaf) {
            $content = Get-Content -LiteralPath $LockFile -Raw -ErrorAction SilentlyContinue
            if ($content -and $content.Contains($Token)) {
                Remove-Item -LiteralPath $LockFile -Force -ErrorAction SilentlyContinue
            }
        }
    } catch {
    }
}

$startTime = Get-Date
$steps = [ordered]@{
    card_core    = 'fail'
    card_port    = 'fail'
    wlm          = 'fail'
    host_unittest = 'fail'
    check_zh_ui  = 'fail'
    qemu         = 'skip'
}
$hostCounts = [ordered]@{
    status  = 'not-run'
    ran     = 0
    skipped = 0
    failures = 0
    errors  = 0
}
$qemuInfo = [ordered]@{
    phase          = $null
    result         = $null
    worker_count   = $null
    stage          = $null
    ready_seconds  = $null
    verdict        = 'not-run'
    lock_waited_seconds = $null
    lock_removed   = $null
}
$wlmBuilt = 0
$bootSha = $null
$portSha = $null
$coreSha = $null

$branch = (& git -C $script:WorktreeFull rev-parse --abbrev-ref HEAD 2>$null | Select-Object -First 1)
$head = (& git -C $script:WorktreeFull rev-parse HEAD 2>$null | Select-Object -First 1)
if (-not $branch) { $branch = $null }
if (-not $head) { $head = $null }

# 1) card-core
Write-Host "[w1-verify] 1/6 card-core"
$coreOut = Join-Path $logRoot 'core'
try {
    Reset-PathInside -Path $coreOut -Root $logRoot
    $rc = Invoke-Logged -Exe $Python -ArgList @('-B', (Join-Path $script:WorktreeFull 'fenestra.py'),
        'card-core', '--output', $coreOut, '--overwrite') -LogPath (Join-Path $logRoot 'card-core.log') -Cwd $script:WorktreeFull
    $coreBoot = Join-Path $coreOut 'FENESTRA\BOOT.BIN'
    if ($rc -eq 0 -and (Test-Path -LiteralPath $coreBoot -PathType Leaf)) {
        $steps.card_core = 'pass'
    }
} catch {
    Add-Content -LiteralPath (Join-Path $logRoot 'card-core.log') -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
}

# 2) card-port
Write-Host "[w1-verify] 2/6 card-port"
$portOut = Join-Path $logRoot 'port'
try {
    Reset-PathInside -Path $portOut -Root $logRoot
    $rc = Invoke-Logged -Exe $Python -ArgList @('-B', (Join-Path $script:WorktreeFull 'fenestra.py'),
        'card-port', '--target', 'z63-c201', '--firmware', $StockEg, '--core', $coreOut,
        '--output', $portOut, '--overwrite') -LogPath (Join-Path $logRoot 'card-port.log') -Cwd $script:WorktreeFull
    $portFile = Join-Path $portOut 'FENESTRA\PORTS\P_236BBD.BIN'
    if ($rc -eq 0 -and (Test-Path -LiteralPath $portFile -PathType Leaf)) {
        $steps.card_port = 'pass'
    }
} catch {
    Add-Content -LiteralPath (Join-Path $logRoot 'card-port.log') -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
}

# 3) all WLMs (14 localized portable modules + debug_bridge when present)
Write-Host "[w1-verify] 3/6 all WLM"
$cardDir = Join-Path $logRoot 'card'
$cardFen = Join-Path $cardDir 'FENESTRA'
try {
    Reset-PathInside -Path $cardDir -Root $logRoot
    New-Item -ItemType Directory -Path $cardFen -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $cardFen 'PORTS') -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $cardFen 'FONTS') -Force | Out-Null

    $wlmLog = Join-Path $logRoot 'wlm-build.log'
    $wlmScript = Join-Path $script:WorktreeFull 'wlm-src\build_wlm.py'
    $wlmRc = 1
    if (Test-Path -LiteralPath $wlmScript -PathType Leaf) {
        $wlmRc = Invoke-Logged -Exe $Python -ArgList @('-B', $wlmScript,
            '--fenestra-sdk', $script:WorktreeFull, '--python', $Python,
            '--output-dir', $cardFen) -LogPath $wlmLog -Cwd $script:WorktreeFull
    } else {
        Set-Content -LiteralPath $wlmLog -Value "FAIL: missing $wlmScript" -Encoding UTF8
    }

    $dbgRc = 0
    $dbgSrc = Join-Path $script:WorktreeFull 'modules\debug_bridge\module.c'
    $dbgRequired = Test-Path -LiteralPath $dbgSrc -PathType Leaf
    $dbgBuilt = $false
    if ($dbgRequired) {
        $dbgOut = Join-Path $logRoot 'debug_bridge'
        Reset-PathInside -Path $dbgOut -Root $logRoot
        $dbgRc = Invoke-Logged -Exe $Python -ArgList @('-B', (Join-Path $script:WorktreeFull 'fenestra.py'),
            'module', $dbgSrc, '--id', 'debug_bridge', '--portable', '--required', '0x310000', '--emit-manifest',
            '--output-dir', $dbgOut, '--overwrite') -LogPath (Join-Path $logRoot 'wlm-debug-bridge.log') -Cwd $script:WorktreeFull
        if ($dbgRc -eq 0) {
            foreach ($name in @('debug_bridge.wlm', 'debug_bridge.manifest.json')) {
                $src = Join-Path $dbgOut $name
                if (Test-Path -LiteralPath $src -PathType Leaf) {
                    Copy-Item -LiteralPath $src -Destination (Join-Path $cardFen $name) -Force
                }
            }
            $dbgBuilt = Test-Path -LiteralPath (Join-Path $cardFen 'debug_bridge.wlm') -PathType Leaf
        }
    }

    if ($steps.card_core -eq 'pass') {
        Copy-Item -LiteralPath (Join-Path $coreOut 'FENESTRA\BOOT.BIN') -Destination (Join-Path $cardFen 'BOOT.BIN') -Force
    }
    if ($steps.card_port -eq 'pass') {
        Copy-Item -LiteralPath (Join-Path $portOut 'FENESTRA\PORTS\P_236BBD.BIN') `
            -Destination (Join-Path $cardFen 'PORTS\P_236BBD.BIN') -Force
    }
    if ($ResolvedHif) {
        Copy-Item -LiteralPath $ResolvedHif -Destination (Join-Path $cardFen 'FONTS\ZH_CN.HIF') -Force
    }

    $requiredWlms = @(
        'ai_model_switch', 'battery_guard', 'cfgmenu', 'compose', 'false_color',
        'gyro_gcsv', 'h265_quality', 'nraw_tier', 'paired_hdr', 'photo_presets',
        'prores_ctrl', 'r3d_ne', 'raw_quality', 'video_color_lut'
    )
    $missing = New-Object System.Collections.Generic.List[string]
    foreach ($id in $requiredWlms) {
        if (-not (Test-Path -LiteralPath (Join-Path $cardFen ($id + '.wlm')) -PathType Leaf)) {
            $missing.Add($id)
        }
    }
    $wlmBuilt = @(Get-ChildItem -LiteralPath $cardFen -Filter '*.wlm' -File -ErrorAction SilentlyContinue).Count
    $debugOk = (-not $dbgRequired) -or $dbgBuilt
    $wlmOk = ($wlmRc -eq 0) -and ($dbgRc -eq 0) -and $debugOk -and ($missing.Count -eq 0)

    # Host tests replay build\c201-integrated\card\FENESTRA by convention.
    $testCardDir = Join-Path $script:WorktreeFull 'build\c201-integrated\card\FENESTRA'
    $worktreeBuild = Join-Path $script:WorktreeFull 'build'
    try {
        Reset-PathInside -Path $testCardDir -Root $worktreeBuild
        New-Item -ItemType Directory -Path $testCardDir -Force | Out-Null
        foreach ($item in Get-ChildItem -LiteralPath $cardFen -Force -ErrorAction SilentlyContinue) {
            Copy-Item -LiteralPath $item.FullName -Destination $testCardDir -Recurse -Force
        }
        Set-Content -LiteralPath (Join-Path $logRoot 'test-card-mirror.log') -Value ("mirrored to " + $testCardDir) -Encoding UTF8
    } catch {
        $wlmOk = $false
        Set-Content -LiteralPath (Join-Path $logRoot 'test-card-mirror.log') -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
    }

    $verifyLine = "wlm_rc=$wlmRc debug_rc=$dbgRc debug_required=$dbgRequired debug_built=$dbgBuilt " +
        "wlm_built=$wlmBuilt missing=" + ($missing -join ',')
    Set-Content -LiteralPath (Join-Path $logRoot 'wlm-verify.log') -Value $verifyLine -Encoding UTF8
    if ($wlmOk) { $steps.wlm = 'pass' }
} catch {
    Add-Content -LiteralPath (Join-Path $logRoot 'wlm-verify.log') -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
}

# 4) full host unittest
Write-Host "[w1-verify] 4/6 host unittest"
$hostLog = Join-Path $logRoot 'host-unittest.log'
$hostRc = Invoke-Logged -Exe $Python -ArgList @('-B', '-m', 'unittest', 'discover', '-s', 'tests', '-v') `
    -LogPath $hostLog -Cwd $script:WorktreeFull
if (Test-Path -LiteralPath $hostLog -PathType Leaf) {
    $hostText = [IO.File]::ReadAllText($hostLog)
    $ranMatches = [regex]::Matches($hostText, '(?m)^Ran (\d+) tests? in ')
    if ($ranMatches.Count -gt 0) {
        $hostCounts.ran = [int]$ranMatches[$ranMatches.Count - 1].Groups[1].Value
    }
    $okMatch = [regex]::Match($hostText, '(?m)^OK(?: \(skipped=(\d+)\))?\s*$')
    if ($okMatch.Success) {
        $hostCounts.status = 'OK'
        if ($okMatch.Groups[1].Success) { $hostCounts.skipped = [int]$okMatch.Groups[1].Value }
    } else {
        $failMatch = [regex]::Match($hostText, '(?m)^FAILED \(([^)]+)\)')
        if ($failMatch.Success) {
            $hostCounts.status = 'FAILED'
            $detail = $failMatch.Groups[1].Value
            $fm = [regex]::Match($detail, 'failures=(\d+)')
            $em = [regex]::Match($detail, 'errors=(\d+)')
            $sm = [regex]::Match($detail, 'skipped=(\d+)')
            if ($fm.Success) { $hostCounts.failures = [int]$fm.Groups[1].Value }
            if ($em.Success) { $hostCounts.errors = [int]$em.Groups[1].Value }
            if ($sm.Success) { $hostCounts.skipped = [int]$sm.Groups[1].Value }
        }
    }
}
if ($hostRc -eq 0 -and $hostCounts.status -eq 'OK') { $steps.host_unittest = 'pass' }

# 5) check_zh_ui
Write-Host "[w1-verify] 5/6 check_zh_ui"
$zhLog = Join-Path $logRoot 'check-zh-ui.log'
if (Test-Path -LiteralPath (Join-Path $script:WorktreeFull 'tests\check_zh_ui.py') -PathType Leaf) {
    $zhRc = Invoke-Logged -Exe $Python -ArgList @('-B', (Join-Path $script:WorktreeFull 'tests\check_zh_ui.py'),
        '--card-dir', $cardFen, '--wlm-src', (Join-Path $script:WorktreeFull 'wlm-src')) `
        -LogPath $zhLog -Cwd $script:WorktreeFull
    if ($zhRc -eq 0) {
        $zhText = ''
        if (Test-Path -LiteralPath $zhLog -PathType Leaf) { $zhText = [IO.File]::ReadAllText($zhLog) }
        if ($zhText -match 'check_zh_ui:\s*PASS') { $steps.check_zh_ui = 'pass' }
    }
} else {
    Set-Content -LiteralPath $zhLog -Value 'FAIL: missing tests\check_zh_ui.py' -Encoding UTF8
}

# 6) one cold QEMU boot, serialized by the lock file in $LockPath
if (-not $SkipQemu) {
    Write-Host "[w1-verify] 6/6 QEMU cold boot"
    foreach ($needed in @(@('FENESTRA_QEMU_FIXTURES', $QemuParitySim), @('FENESTRA_QEMU', $QemuPath))) {
        if (-not $needed[1]) { throw "Set $($needed[0]) to run the QEMU cold boot (or pass -SkipQemu)." }
    }
    $qemuInfo.verdict = 'fail'
    $qemuLog = Join-Path $logRoot 'qemu.log'
    $qemuDir = Join-Path $logRoot 'qemu'
    $qemuRc = 1
    $qemuPass = $false
    try {
        $preErrors = New-Object System.Collections.Generic.List[string]
        if (-not (Test-Path -LiteralPath $Python -PathType Leaf)) { $preErrors.Add("missing python: $Python") }
        if (-not (Test-Path -LiteralPath $QemuPath -PathType Leaf)) { $preErrors.Add("missing qemu: $QemuPath") }
        if (-not (Test-Path -LiteralPath $FlowScript -PathType Leaf)) { $preErrors.Add("missing flow script: $FlowScript") }
        if (-not (Test-Path -LiteralPath $StockEg -PathType Leaf)) { $preErrors.Add("missing stock EG: $StockEg") }
        foreach ($n in @('loader.zplugin', 'mcu.bi', 'li.bi', 'bars.raw', 'snor.bin', 'nand.img', 'S_236BBD.0', 'GYRO.ON')) {
            $fp = Join-Path $FixturesDir $n
            if (-not (Test-Path -LiteralPath $fp -PathType Leaf)) { $preErrors.Add("missing fixture: $fp") }
        }
        if (-not (Test-Path -LiteralPath (Join-Path $cardFen 'BOOT.BIN') -PathType Leaf)) { $preErrors.Add('missing built BOOT.BIN') }
        if (-not (Test-Path -LiteralPath (Join-Path $cardFen 'PORTS\P_236BBD.BIN') -PathType Leaf)) { $preErrors.Add('missing built P_236BBD.BIN') }
        if ($preErrors.Count -gt 0) {
            Set-Content -LiteralPath $qemuLog -Value ("FAIL: " + ($preErrors -join '; ')) -Encoding UTF8
        } else {
            Reset-PathInside -Path $qemuDir -Root $logRoot
            New-Item -ItemType Directory -Path $qemuDir -Force | Out-Null

            $installRc = Invoke-Logged -Exe $Python -ArgList @('-B', $FlowScript, 'install',
                '--zplugin', (Join-Path $FixturesDir 'loader.zplugin'),
                '--eg', $StockEg,
                '--out-eg', (Join-Path $qemuDir 'eg.installed.bin'),
                '--store', (Join-Path $qemuDir 'plugin-store.bin')) `
                -LogPath (Join-Path $logRoot 'qemu-install.log') -Cwd $script:WorktreeFull
            $egReady = Test-Path -LiteralPath (Join-Path $qemuDir 'eg.installed.bin') -PathType Leaf
            $storeReady = Test-Path -LiteralPath (Join-Path $qemuDir 'plugin-store.bin') -PathType Leaf

            $cardArgs = @('-B', $FlowScript, 'card', '--out', (Join-Path $qemuDir 'card.raw'),
                '--boot', (Join-Path $cardFen 'BOOT.BIN'),
                '--port', (Join-Path $cardFen 'PORTS\P_236BBD.BIN'),
                '--layout', 'root',
                '--extra', ('S_236BBD.0=' + (Join-Path $FixturesDir 'S_236BBD.0')),
                '--extra', ('GYRO.ON=' + (Join-Path $FixturesDir 'GYRO.ON')))
            foreach ($wlm in Get-ChildItem -LiteralPath $cardFen -Filter '*.wlm' -File -ErrorAction SilentlyContinue) {
                $cardArgs += @('--wlm', $wlm.FullName)
            }
            $cardRc = Invoke-Logged -Exe $Python -ArgList $cardArgs -LogPath (Join-Path $logRoot 'qemu-card.log') -Cwd $script:WorktreeFull
            $cardReady = Test-Path -LiteralPath (Join-Path $qemuDir 'card.raw') -PathType Leaf

            if ($installRc -ne 0 -or -not $egReady -or -not $storeReady -or $cardRc -ne 0 -or -not $cardReady) {
                Set-Content -LiteralPath $qemuLog -Value ("FAIL: qemu setup install_rc=$installRc card_rc=$cardRc eg=$egReady store=$storeReady card=$cardReady") -Encoding UTF8
            } else {
                $lock = Acquire-QemuLock -LockFile $LockPath -TimeoutSeconds $LockTimeoutSec
                $qemuInfo.lock_waited_seconds = $lock.Waited
                if (-not $lock.Acquired) {
                    Set-Content -LiteralPath $qemuLog -Value ("FAIL: lock timeout after " + $lock.Waited + "s: " + $LockPath) -Encoding UTF8
                } else {
                    try {
                        $port = Get-FreeTcpPort
                        $runDir = Join-Path $qemuDir 'run'
                        $qemuRc = Invoke-Logged -Exe $Python -ArgList @('-B', $FlowScript, 'run',
                            '--qemu', $QemuPath,
                            '--bios', (Join-Path $qemuDir 'eg.installed.bin'),
                            '--store', (Join-Path $qemuDir 'plugin-store.bin'),
                            '--card', (Join-Path $qemuDir 'card.raw'),
                            '--fixtures', $FixturesDir,
                            '--run-dir', $runDir,
                            '--port', [string]$port,
                            '--timeout', [string]$QemuTimeoutSec,
                            '--settle', '2',
                            '--style', 'default') -LogPath (Join-Path $logRoot 'qemu-run.log') -Cwd $script:WorktreeFull

                        $resultPath = Join-Path $runDir 'result.json'
                        if (Test-Path -LiteralPath $resultPath -PathType Leaf) {
                            try {
                                $j = Get-Content -LiteralPath $resultPath -Raw -ErrorAction Stop | ConvertFrom-Json
                                $names = $j.PSObject.Properties.Name
                                if ($names -contains 'phase') { $qemuInfo.phase = $j.phase }
                                if ($names -contains 'result') { $qemuInfo.result = $j.result }
                                if ($names -contains 'stage') { $qemuInfo.stage = $j.stage }
                                if ($names -contains 'ready_seconds') { $qemuInfo.ready_seconds = $j.ready_seconds }
                                if ($names -contains 'port_state' -and $j.port_state) {
                                    $pnames = $j.port_state.PSObject.Properties.Name
                                    if ($pnames -contains 'worker_count') { $qemuInfo.worker_count = $j.port_state.worker_count }
                                }
                            } catch {
                                Add-Content -LiteralPath $qemuLog -Value ("FAIL: result parse error: " + $_.Exception.Message) -Encoding UTF8
                            }
                        } else {
                            Add-Content -LiteralPath $qemuLog -Value ("FAIL: missing result.json (run_rc=" + $qemuRc + ")") -Encoding UTF8
                        }

                        $phaseOk = ($null -ne $qemuInfo.phase) -and ([int]$qemuInfo.phase -eq 4)
                        $resultOk = ($null -ne $qemuInfo.result) -and ([int]$qemuInfo.result -eq 0)
                        $workerOk = ($null -ne $qemuInfo.worker_count) -and ([int]$qemuInfo.worker_count -gt 0)
                        $qemuPass = ($qemuRc -eq 0) -and $phaseOk -and $resultOk -and $workerOk
                        if ($qemuPass) { $qemuInfo.verdict = 'pass' } else { $qemuInfo.verdict = 'fail' }
                        $judgeLine = "phase=$($qemuInfo.phase) result=$($qemuInfo.result) worker_count=$($qemuInfo.worker_count) stage=$($qemuInfo.stage) verdict=$($qemuInfo.verdict)"
                        Set-Content -LiteralPath (Join-Path $logRoot 'qemu-judge.log') -Value $judgeLine -Encoding UTF8
                        Add-Content -LiteralPath $qemuLog -Value $judgeLine -Encoding UTF8
                        if ($qemuPass) { $steps.qemu = 'pass' } else { $steps.qemu = 'fail' }
                    } catch {
                        $steps.qemu = 'fail'
                        $qemuInfo.verdict = 'fail'
                        Add-Content -LiteralPath $qemuLog -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
                    } finally {
                        Release-QemuLock -LockFile $LockPath -Token $lock.Token
                        $qemuInfo.lock_removed = -not (Test-Path -LiteralPath $LockPath -PathType Leaf)
                    }
                }
            }
        }
    } catch {
        $steps.qemu = 'fail'
        $qemuInfo.verdict = 'fail'
        Add-Content -LiteralPath $qemuLog -Value ("ERROR: " + $_.Exception.Message) -Encoding UTF8
    }

    if ($qemuPass) {
        foreach ($rel in @('card.raw', 'eg.installed.bin', 'plugin-store.bin', 'run\snor.bin', 'run\nand.img')) {
            try { Remove-FileInside -Path (Join-Path $qemuDir $rel) -Root $qemuDir } catch {}
        }
    }
} else {
    Set-Content -LiteralPath (Join-Path $logRoot 'qemu.log') -Value 'SKIPPED: -SkipQemu' -Encoding UTF8
    $qemuInfo.verdict = 'skipped'
}

$bootSha = Get-Sha256OrNull -Path (Join-Path $cardFen 'BOOT.BIN')
$portSha = Get-Sha256OrNull -Path (Join-Path $cardFen 'PORTS\P_236BBD.BIN')
$coreSha = Get-Sha256OrNull -Path (Join-Path $coreOut 'FENESTRA\BOOT.BIN')

$allOk = $true
foreach ($key in @('card_core', 'card_port', 'wlm', 'host_unittest', 'check_zh_ui')) {
    if ($steps[$key] -ne 'pass') { $allOk = $false }
}
if (-not $SkipQemu -and $steps.qemu -ne 'pass') { $allOk = $false }
$summary = [ordered]@{
    ok              = $allOk
    worktree        = $script:WorktreeFull
    branch          = $branch
    head            = $head
    steps           = $steps
    host_unittest   = $hostCounts
    wlm_built       = $wlmBuilt
    boot_sha256     = $bootSha
    port_sha256     = $portSha
    qemu            = $qemuInfo
    logs            = $logRoot
    duration_seconds = [math]::Round(((Get-Date) - $startTime).TotalSeconds, 1)
}
Write-Output ($summary | ConvertTo-Json -Compress -Depth 8)
if ($allOk) { exit 0 } else { exit 1 }
