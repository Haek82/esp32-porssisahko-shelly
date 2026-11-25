$ErrorActionPreference = "Stop"
. C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1
if ($env:IDF_PATH -notmatch '5\.5') { Write-Error "Wrong ESP-IDF: $env:IDF_PATH"; exit 1 }
if (-not (Get-Command xtensa-esp32s3-elf-gcc -ErrorAction SilentlyContinue)) {
    $xt = Get-ChildItem "C:\Espressif\tools\tools\xtensa-esp-elf\esp-14*\xtensa-esp-elf\bin" | Select-Object -First 1
    $env:PATH = "$($xt.FullName);$env:PATH"
}
Set-Location (Join-Path $PSScriptRoot "..\..\..")
if (-not (Test-Path test/target/t10/build/config/sdkconfig.h)) {
    idf.py -C test/target/t10 -B test/target/t10/build set-target esp32s3
}
idf.py -C test/target/t10 -B test/target/t10/build build
