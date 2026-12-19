<#
.SYNOPSIS
Replace matching files under <Drive>\FENESTRA from a built FENESTRA package.
.DESCRIPTION
Only files present in -Pkg are written. Existing target files are backed up
under <repo>\out\backup-<timestamp>\FENESTRA before any write. After copying,
the volume is flushed and every written file is verified by SHA-256.
Nothing outside <Drive>\FENESTRA is modified; no delete or format is performed.
#>
[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'Medium')]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Pkg,

    [string]$Drive = 'E:'
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

function Test-ReparsePoint {
    param([string]$Path, [string]$Label)
    if (-not (Test-Path -LiteralPath $Path)) { return }
    $item = Get-Item -LiteralPath $Path -Force
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "$Label contains a reparse point: $($item.FullName)"
    }
}

function Assert-NoReparseTree {
    param([string]$Path, [string]$Label)
    Test-ReparsePoint -Path $Path -Label $Label
    foreach ($item in @(Get-ChildItem -LiteralPath $Path -Recurse -Force -ErrorAction SilentlyContinue)) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "$Label contains a reparse point: $($item.FullName)"
        }
    }
}

function Assert-NoReparseSegments {
    param([string]$Root, [string]$Path)
    if (-not (Test-Path -LiteralPath $Root)) { return }
    Test-ReparsePoint -Path $Root -Label 'Target FENESTRA'
    $relative = $Path.Substring($Root.Length).TrimStart('\', '/')
    $current = $Root
    foreach ($part in ($relative -split '[\\/]' | Where-Object { $_ })) {
        $current = Join-Path $current $part
        Test-ReparsePoint -Path $current -Label 'Target FENESTRA'
    }
}

$pkgItem = Get-Item -LiteralPath $Pkg -Force
if (-not $pkgItem.PSIsContainer) { throw "Pkg is not a directory: $($pkgItem.FullName)" }
$pkgFull = $pkgItem.FullName.TrimEnd('\', '/')
if ([IO.Path]::GetFileName($pkgFull) -ine 'FENESTRA') {
    throw "Pkg must point to the package's FENESTRA directory: $pkgFull"
}
Assert-NoReparseTree -Path $pkgFull -Label 'Pkg'

if ($Drive -notmatch '^([A-Za-z]):[\\/]?$') {
    throw "Drive must be a drive root such as E: (received: $Drive)"
}
$driveLetter = $Matches[1].ToUpperInvariant()
$driveRoot = "${driveLetter}:\"
if (-not (Test-Path -LiteralPath $driveRoot -PathType Container)) {
    throw "Drive root is not available: $driveRoot"
}

$targetFen = [IO.Path]::GetFullPath((Join-Path $driveRoot 'FENESTRA')).TrimEnd('\', '/')
$targetPrefix = $targetFen + '\'
if (-not $targetFen.StartsWith($driveRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw "Resolved target escaped the drive root: $targetFen"
}
if (Test-Path -LiteralPath $targetFen) {
    $targetFenItem = Get-Item -LiteralPath $targetFen -Force
    if (-not $targetFenItem.PSIsContainer) { throw "Target FENESTRA is not a directory: $targetFen" }
    Test-ReparsePoint -Path $targetFen -Label 'Target FENESTRA'
}

$sourceFiles = @(Get-ChildItem -LiteralPath $pkgFull -Recurse -File -Force | Sort-Object FullName)
if ($sourceFiles.Count -eq 0) { throw "Pkg contains no files: $pkgFull" }

$entries = New-Object System.Collections.Generic.List[object]
$overwritten = New-Object System.Collections.Generic.List[object]
foreach ($file in $sourceFiles) {
    if ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Pkg contains a reparse point file: $($file.FullName)"
    }
    $relative = $file.FullName.Substring($pkgFull.Length + 1)
    if ([IO.Path]::IsPathRooted($relative) -or $relative -match '(^|[\\/])\.\.([\\/]|$)') {
        throw "Unsafe package-relative path: $relative"
    }
    $target = [IO.Path]::GetFullPath((Join-Path $targetFen $relative))
    if (-not $target.StartsWith($targetPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing target path outside FENESTRA: $target"
    }
    Assert-NoReparseSegments -Root $driveRoot -Path $target
    $entry = [pscustomobject]@{
        Source = $file.FullName
        Relative = $relative
        Target = $target
        SourceHash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    $entries.Add($entry)
    if (Test-Path -LiteralPath $target -PathType Leaf) {
        Test-ReparsePoint -Path $target -Label 'Target file'
        $beforeHash = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
        $overwritten.Add([pscustomobject]@{
            Target = $target
            Relative = $relative
            BeforeHash = $beforeHash
        })
    } elseif (Test-Path -LiteralPath $target) {
        throw "Target exists but is not a file: $target"
    }
}

$repoRoot = Split-Path -Parent $PSScriptRoot
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$backupRoot = Join-Path $repoRoot ("out\backup-$stamp")
$suffix = 2
while (Test-Path -LiteralPath $backupRoot) {
    $backupRoot = Join-Path $repoRoot ("out\backup-$stamp-$suffix")
    $suffix++
}

$resource = "$driveRoot FENESTRA"
$operation = "Replace $($entries.Count) FENESTRA files; back up $($overwritten.Count) overwritten file(s)"
if (-not $PSCmdlet.ShouldProcess($resource, $operation)) {
    Write-Host "[write-card] WhatIf: no files written; target=$targetFen"
    return
}

if ($overwritten.Count -gt 0) {
    $backupFen = Join-Path $backupRoot 'FENESTRA'
    foreach ($item in $overwritten) {
        $backupPath = Join-Path $backupFen $item.Relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $backupPath) -Force | Out-Null
        Copy-Item -LiteralPath $item.Target -Destination $backupPath -Force
        $backupHash = (Get-FileHash -LiteralPath $backupPath -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($backupHash -ne $item.BeforeHash) {
            throw "Backup verification failed for $($item.Relative)"
        }
    }
    Write-Host "[write-card] backup: $backupRoot"
}

New-Item -ItemType Directory -Path $targetFen -Force | Out-Null
Test-ReparsePoint -Path $targetFen -Label 'Target FENESTRA'
foreach ($entry in $entries) {
    $parent = Split-Path -Parent $entry.Target
    if (($parent -ine $targetFen) -and
        (-not $parent.StartsWith($targetPrefix, [StringComparison]::OrdinalIgnoreCase))) {
        throw "Refusing target parent outside FENESTRA: $parent"
    }
    Assert-NoReparseSegments -Root $driveRoot -Path $entry.Target
    New-Item -ItemType Directory -Path $parent -Force | Out-Null
    Assert-NoReparseSegments -Root $driveRoot -Path $entry.Target
    [IO.File]::Copy($entry.Source, $entry.Target, $true)
}

if (-not ('CardPkg.VolumeFlush' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace CardPkg
{
    public static class VolumeFlush
    {
        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        private static extern IntPtr CreateFileW(
            string name, uint access, uint share, IntPtr security,
            uint disposition, uint flags, IntPtr template);

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool FlushFileBuffers(IntPtr handle);

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool CloseHandle(IntPtr handle);

        public static void Flush(string device)
        {
            IntPtr handle = CreateFileW(device, 0xC0000000u, 3u, IntPtr.Zero, 3u, 0u, IntPtr.Zero);
            if (handle == new IntPtr(-1)) {
                throw new Win32Exception(Marshal.GetLastWin32Error());
            }
            try {
                if (!FlushFileBuffers(handle)) {
                    throw new Win32Exception(Marshal.GetLastWin32Error());
                }
            } finally {
                CloseHandle(handle);
            }
        }
    }
}
'@
}

$devicePath = "\\.\${driveLetter}:"
try {
    [CardPkg.VolumeFlush]::Flush($devicePath)
} catch {
    throw "Volume flush failed for $driveRoot ($devicePath): $($_.Exception.Message)"
}

$mismatches = New-Object System.Collections.Generic.List[string]
foreach ($entry in $entries) {
    if (-not (Test-Path -LiteralPath $entry.Target -PathType Leaf)) {
        $mismatches.Add("$($entry.Relative): missing after write")
        continue
    }
    $writtenHash = (Get-FileHash -LiteralPath $entry.Target -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($writtenHash -ne $entry.SourceHash) {
        $mismatches.Add("$($entry.Relative): expected $($entry.SourceHash), got $writtenHash")
    }
}
if ($mismatches.Count -gt 0) {
    foreach ($line in $mismatches) { Write-Error $line -ErrorAction Continue }
    throw "Hash verification failed for $($mismatches.Count) file(s); backups (if any): $backupRoot"
}

Write-Host ("[write-card] OK  verified={0} overwritten={1}" -f $entries.Count, $overwritten.Count)
Write-Host ("[write-card] target={0}" -f $targetFen)
