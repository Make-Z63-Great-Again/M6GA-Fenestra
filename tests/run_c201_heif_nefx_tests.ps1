param(
    [string]$Gcc = "<local-path>",
    [string]$FixtureDir = "<local-path>"
)
$ErrorActionPreference = "Stop"
$Repo = Split-Path -Parent $PSScriptRoot
$OutDir = Join-Path $Repo "out\kimi-k3-heif"
$env:Path = (Split-Path -Parent $Gcc) + ";" + $env:Path
New-Item -ItemType Directory -Force $OutDir | Out-Null

$Sources = @(
    (Join-Path $Repo "tests\test_c201_heif_nefx_port.c"),
    (Join-Path $Repo "adapters\fenestra\c201_heif_nefx_port.c"),
    (Join-Path $Repo "core\heif_box\heif_box_core.c"),
    (Join-Path $Repo "core\nefx_merge\nefx_merge_core.c")
)
$Flags = @("-std=c99", "-Wall", "-Wextra", "-Wconversion", "-Wshadow", "-pedantic", "-Werror", "-O2", "-I" + (Join-Path $Repo "adapters\fenestra"))

& $Gcc @Flags @Sources -o (Join-Path $OutDir "test_port.exe")
if ($LASTEXITCODE -ne 0) { throw "compile failed" }
& (Join-Path $OutDir "test_port.exe") $FixtureDir
if ($LASTEXITCODE -ne 0) { throw "test failed" }

& $Gcc @Flags (Join-Path $FixtureDir "..\..\dot-wave3-cores\heif\test_heif_box_core.c") (Join-Path $Repo "core\heif_box\heif_box_core.c") -o (Join-Path $OutDir "test_heif_core.exe") 2>$null
if ($LASTEXITCODE -eq 0) {
    Push-Location $FixtureDir
    try { & (Join-Path $OutDir "test_heif_core.exe") } finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) { throw "heif_box_core upstream test failed" }
}
