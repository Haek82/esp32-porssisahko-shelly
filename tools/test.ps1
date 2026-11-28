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

# Text encoding guard: Finnish UI strings must be plain UTF-8. Double-encoded text (the UTF-8 bytes
# of a-umlaut shown as two cp1252 characters) appears as garbage on the panel. Generated font files are
# skipped (their header comment lists glyph ranges). Keep this script ASCII-only: Windows PowerShell
# 5.1 reads .ps1 files without a BOM as ANSI.
# Matches a UTF-8 lead byte shown as a Latin-1 letter followed by a continuation byte shown as a
# Latin-1 symbol or C1 control character (e.g. U+00C3 U+00A4), plus the common cp1252 form of
# "a-circumflex euro" that starts a double-encoded dash/quote.
$mojibake = [regex]'[\u00C2-\u00F4][\u0080-\u00BF]|\u00E2\u20AC'
$bad = Get-ChildItem -Path (Join-Path $repo 'components'), (Join-Path $repo 'main') -Recurse -File -Include *.c, *.h, *.html |
    Where-Object { $_.FullName -notlike '*\fonts\*' } |
    Where-Object { $mojibake.IsMatch([System.IO.File]::ReadAllText($_.FullName, [System.Text.Encoding]::UTF8)) }
if ($bad) {
    Write-Host "FAILED: double-encoded UTF-8 text in:" -ForegroundColor Red
    $bad | ForEach-Object { Write-Host "  $($_.FullName)" -ForegroundColor Red }
    exit 1
}

Write-Host "All host tests passed (text encoding OK)." -ForegroundColor Green
exit 0
