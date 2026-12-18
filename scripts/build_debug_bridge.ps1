param(
    [string]$Python = "python",
    [string]$OutputDir = "build\debug_bridge"
)

$ErrorActionPreference = "Stop"
& $Python -B fenestra.py module modules\debug_bridge\module.c `
    --id debug_bridge --portable --required 0x310000 `
    --output-dir $OutputDir --overwrite
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
