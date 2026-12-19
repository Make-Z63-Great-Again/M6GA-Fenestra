param(
    [Parameter(Mandatory=$true)][string]$Package,
    [string]$Runner = $env:FENESTRA_QEMU_RUNNER,
    [string]$Out = (Join-Path $Package 'qemu-gate')
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath (Join-Path $Package 'FENESTRA\BOOT.BIN'))) { throw "package missing FENESTRA/BOOT.BIN" }
if (-not $Runner -or -not (Test-Path -LiteralPath $Runner -PathType Leaf)) { throw "set FENESTRA_QEMU_RUNNER to the approved Z6III QEMU runner" }
New-Item -ItemType Directory -Path $Out -Force | Out-Null
$scenarios = @('all-off-cold','safe-key-cold','module-fault-recovery','gate-toggle-writeback')
foreach ($scenario in $scenarios) {
    $case = Join-Path $Out $scenario
    New-Item -ItemType Directory -Path $case -Force | Out-Null
    & $Runner --package $Package --scenario $scenario --phase 4 --stage 8 --output $case
    if ($LASTEXITCODE -ne 0) { throw "QEMU gate failed: $scenario" }
}
Write-Host "QEMU V4 gate passed: $Out"
