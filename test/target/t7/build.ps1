# Usage: powershell -ExecutionPolicy Bypass -File test\target\t7\build.ps1 [-Plugs 3] [-Scenario 0] [-Clean]
param([int]$Plugs = 1, [int]$Scenario = 0, [int]$Speed = 1, [switch]$Clean)
$ErrorActionPreference = "Stop"
. C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1
if ($env:IDF_PATH -notmatch '5\.5') { Write-Error "Wrong ESP-IDF: $env:IDF_PATH"; exit 1 }
if (-not (Get-Command xtensa-esp32s3-elf-gcc -ErrorAction SilentlyContinue)) {
    $xt = Get-ChildItem "C:\Espressif\tools\tools\xtensa-esp-elf\esp-14*\xtensa-esp-elf\bin" | Select-Object -First 1
    $env:PATH = "$($xt.FullName);$env:PATH"
}
Set-Location (Join-Path $PSScriptRoot "..\..\..")
$b = "test/target/t7/build-t7"
if ($Clean) { Remove-Item -Recurse -Force $b, test/target/t7/sdkconfig -ErrorAction SilentlyContinue }
if (-not (Test-Path "$b/config/sdkconfig.h")) {
    idf.py -C test/target/t7 -B $b set-target esp32s3
    if ($LASTEXITCODE -ne 0) { exit 1 }
}
idf.py -C test/target/t7 -B $b "-DT7_PLUGS=$Plugs" "-DT7_SCENARIO=$Scenario" "-DT7_SPEED=$Speed" build
exit $LASTEXITCODE
