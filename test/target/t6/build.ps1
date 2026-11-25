$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
. C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1
if (-not (Get-Command xtensa-esp32s3-elf-gcc -ErrorAction SilentlyContinue)) {
    $xt = Get-ChildItem "C:\Espressif\tools\tools\xtensa-esp-elf\esp-14*\xtensa-esp-elf\bin" | Select-Object -First 1
    $env:PATH = "$($xt.FullName);$env:PATH"
}
if (-not (Test-Path build-t6\config\sdkconfig.h)) { idf.py -B build-t6 -D SDKCONFIG=build-t6/sdkconfig set-target esp32s3 }
idf.py -B build-t6 -D SDKCONFIG=build-t6/sdkconfig build
