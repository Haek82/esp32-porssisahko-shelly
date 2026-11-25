# Build / flash the porssi_panel firmware (ESP-IDF v5.5.4, esp32s3).
#   .\tools\build.ps1                     build
#   .\tools\build.ps1 -Clean              delete build\ and sdkconfig, then build
#   .\tools\build.ps1 -Flash -Port COM5   build, flash and monitor
# NOTE: sdkconfig overrides sdkconfig.defaults. After editing sdkconfig.defaults
# you must delete sdkconfig (use -Clean) or the change does not reach the build.
param(
    [switch]$Flash,
    [string]$Port,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root

. C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1
if ($env:IDF_PATH -notmatch '5\.5') { Write-Error "Wrong ESP-IDF active: $env:IDF_PATH"; exit 1 }

# The EIM profile only puts the RISC-V toolchain on PATH (installed for the P4
# projects). The S3 needs xtensa-esp-elf 14.2 (installed with
# `idf_tools.py install --targets esp32s3`); add it when it is missing.
if (-not (Get-Command xtensa-esp32s3-elf-gcc -ErrorAction SilentlyContinue)) {
    $xt = Get-ChildItem "C:\Espressif\tools\tools\xtensa-esp-elf\esp-14*\xtensa-esp-elf\bin" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $xt) { Write-Error "xtensa-esp-elf 14.2 missing: run idf_tools.py install --targets esp32s3"; exit 1 }
    $env:PATH = "$($xt.FullName);$env:PATH"
}

if ($Clean) {
    Remove-Item -Recurse -Force (Join-Path $root "build") -ErrorAction SilentlyContinue
    Remove-Item -Force (Join-Path $root "sdkconfig") -ErrorAction SilentlyContinue
}
Write-Host "Reminder: after editing sdkconfig.defaults, delete sdkconfig (-Clean)." -ForegroundColor Yellow

if (-not (Test-Path (Join-Path $root "build\config\sdkconfig.h"))) {
    idf.py -B build set-target esp32s3
    if ($LASTEXITCODE -ne 0) { Write-Error "set-target failed"; exit 1 }
}

$idfArgs = @("-B", "build")
if ($Flash) {
    if (-not $Port) { Write-Error "-Flash needs -Port COMx"; exit 1 }
    $idfArgs += @("-p", $Port, "build", "flash", "monitor")
} else {
    $idfArgs += "build"
}
idf.py @idfArgs
if ($LASTEXITCODE -ne 0) { Write-Error "idf.py failed"; exit 1 }
