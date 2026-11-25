# Regenerates the LVGL font C files in this directory (needs node + npm; Windows PowerShell 5.1 or later).
#   powershell -ExecutionPolicy Bypass -File main\ui\fonts\gen_fonts.ps1 [-Src <work dir>]
# Fonts (both SIL OFL 1.1, from npm, packed with `npm pack`, not committed):
#   Inter SemiBold latin   @fontsource/inter           (UI text, digits)
#   Noto Sans Math Regular @fontsource/noto-sans-math  (only U+2264 / U+2265; Inter has no <= >=)
param([string]$Src = (Join-Path $env:TEMP "ps_fontsrc"))
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force $Src | Out-Null
foreach ($pkg in @(@("inter", "@fontsource/inter"), @("math", "@fontsource/noto-sans-math"))) {
    $dir = Join-Path $Src $pkg[0]
    if (-not (Test-Path (Join-Path $dir "package\files"))) {
        New-Item -ItemType Directory -Force $dir | Out-Null
        Push-Location $Src
        $tgz = (npm pack $pkg[1] --silent | Select-Object -Last 1).Trim()
        tar -xf $tgz -C $dir
        Pop-Location
    }
}
$inter = Join-Path $Src "inter\package\files\inter-latin-600-normal.woff"
$math  = Join-Path $Src "math\package\files\noto-sans-math-latin-400-normal.woff"

# UI font: ASCII, Latin-1 (aouAOU, degree, middle dot), en/em dash, bullet, ellipsis, single guillemets, <= >=.
foreach ($s in 14, 16, 18, 22, 26, 30) {
    npx --yes lv_font_conv --font $inter --size $s --bpp 4 --no-compress --no-kerning `
        -r 0x20-0x7E -r 0xA0-0xFF -r 0x2013-0x2014 -r 0x2022 -r 0x2026 -r 0x2039-0x203A `
        --font $math -r 0x2264-0x2265 `
        --format lvgl --lv-include lvgl.h --lv-font-name ps_ui_$s -o ps_ui_$s.c
    if ($LASTEXITCODE -ne 0) { throw "lv_font_conv failed for ps_ui_$s" }
}
# Price digits, 96 px: 0-9 , . -
npx --yes lv_font_conv --font $inter --size 96 --bpp 4 --no-compress --no-kerning `
    --symbols "0123456789,.-" `
    --format lvgl --lv-include lvgl.h --lv-font-name ps_num_96 -o ps_num_96.c
if ($LASTEXITCODE -ne 0) { throw "lv_font_conv failed for ps_num_96" }

# keep local paths out of the generated files
foreach ($f in Get-ChildItem ps_*.c) {
    $t = (Get-Content $f.FullName -Raw) -replace '--font \S+', '--font <src>'
    [IO.File]::WriteAllText($f.FullName, $t, (New-Object Text.UTF8Encoding $false))
}
