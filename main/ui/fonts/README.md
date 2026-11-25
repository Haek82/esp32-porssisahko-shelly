# UI fonts

Generated LVGL C files, committed so a normal build needs neither node nor the font files.

| File | Font | Content |
|---|---|---|
| `ps_ui_14.c`, `_16`, `_18`, `_22`, `_26`, `_30` | Inter SemiBold (latin subset) + two glyphs from Noto Sans Math | U+0020-007E, U+00A0-00FF (includes äöåÄÖÅ, degree, middle dot), U+2013-2014 (dashes), U+2022 (bullet), U+2026 (ellipsis), U+2039-203A (single guillemets), U+2264-2265 (<=, >=) |
| `ps_num_96.c` | Inter SemiBold | `0123456789,.-` only (price digits) |

4 bpp, uncompressed, no kerning (like nav). Inter has no U+2264/2265, so those two glyphs come from Noto Sans Math Regular
(slightly lighter than the text, only used for thresholds).
Both fonts are SIL Open Font License 1.1 (npm packages `@fontsource/inter` and `@fontsource/noto-sans-math`).

## Regenerate

Needs node and npm (`npx lv_font_conv` is downloaded on first use). From the project root, Windows PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File main\ui\fonts\gen_fonts.ps1
```

`gen_fonts.ps1` downloads both packages with `npm pack` into `%TEMP%\ps_fontsrc` (or `-Src <dir>`), then runs, for each size S in 14, 16, 18, 22, 26, 30:

```powershell
npx --yes lv_font_conv --font <inter-latin-600-normal.woff> --size S --bpp 4 --no-compress --no-kerning `
    -r 0x20-0x7E -r 0xA0-0xFF -r 0x2013-0x2014 -r 0x2022 -r 0x2026 -r 0x2039-0x203A `
    --font <noto-sans-math-latin-400-normal.woff> -r 0x2264-0x2265 `
    --format lvgl --lv-include lvgl.h --lv-font-name ps_ui_S -o ps_ui_S.c
```

and for the price digits:

```powershell
npx --yes lv_font_conv --font <inter-latin-600-normal.woff> --size 96 --bpp 4 --no-compress --no-kerning `
    --symbols "0123456789,.-" `
    --format lvgl --lv-include lvgl.h --lv-font-name ps_num_96 -o ps_num_96.c
```

Finally the local font paths in the file headers are replaced by `<src>`. The woff files are at
`<Src>\inter\package\files\inter-latin-600-normal.woff` and `<Src>\math\package\files\noto-sans-math-latin-400-normal.woff`.

To add a glyph, add it to the `-r` list (and to the UI-font list in `gen_fonts.ps1`), regenerate, and commit the C files.
