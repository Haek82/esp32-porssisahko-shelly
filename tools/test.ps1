# Builds and runs the PC host tests (test/host). Windows PowerShell 5.1.
# Usage: powershell -ExecutionPolicy Bypass -File tools/test.ps1 [-Filter <ctest regex>]
param(
    [string]$Filter = ''
)

$repo  = Split-Path -Parent $PSScriptRoot
$src   = Join-Path $repo 'test\host'
$build = Join-Path $src 'build'

$env:Path = "$env:USERPROFILE\scoop\apps\gcc\current\bin;" +
            "C:\Espressif\tools\cmake\3.30.2\bin;" +
            "C:\Espressif\tools\ninja\1.12.1;" + $env:Path

foreach ($tool in 'cmake', 'ninja', 'ctest', 'gcc') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Write-Host "ERROR: '$tool' not found on PATH" -ForegroundColor Red
        exit 1
    }
}

if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    & cmake -S $src -B $build -G Ninja -DCMAKE_C_COMPILER=gcc
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAILED: configure" -ForegroundColor Red
        exit 1
    }
}

& cmake --build $build
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAILED: build" -ForegroundColor Red
    exit 1
}

$ctestArgs = @('--test-dir', $build, '--output-on-failure', '--no-tests=error')
if ($Filter -ne '') {
    $ctestArgs += @('-R', $Filter)
}
& ctest @ctestArgs
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAILED: tests" -ForegroundColor Red
    exit 1
}

Write-Host "All host tests passed." -ForegroundColor Green
exit 0
