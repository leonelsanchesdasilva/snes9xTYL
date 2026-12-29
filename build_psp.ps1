param(
    [string]$Target = "cm",
    [switch]$Clean,
    [switch]$Run,
    [int]$Jobs = 8,
    [string]$WslDistro = "Ubuntu-22.04",
    [string]$PspDev = "/home/leonel/pspdev",
    [string]$PpssppPath = "C:\Program Files\PPSSPP\PPSSPPWindows64.exe"
)

$ErrorActionPreference = "Stop"

$cleanCmd = if ($Clean) { "make clean && " } else { "" }
$makeCmd = if ($Target -eq "clean") { "make clean" } else { "${cleanCmd}make $Target -j$Jobs" }
$bashCmd = "export PSPDEV=$PspDev && export PATH=$PspDev/bin:$PspDev/psp/bin:/usr/local/bin:/usr/bin:/bin && cd /mnt/d/Estudos/snes9xTYL && $makeCmd"

Write-Host "Building '$Target' in WSL ($WslDistro)..." -ForegroundColor Cyan
wsl -d $WslDistro -- bash -c $bashCmd
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

if ($Run -and $Target -ne "clean") {
    $eb = Join-Path $PSScriptRoot "Releases\EBOOT.PBP"
    if (-not (Test-Path $eb)) {
        throw "EBOOT.PBP not found at $eb"
    }
    if (-not (Test-Path $PpssppPath)) {
        throw "PPSSPP not found at $PpssppPath"
    }
    Write-Host "Launching $eb in PPSSPP..." -ForegroundColor Green
    & $PpssppPath $eb
}
