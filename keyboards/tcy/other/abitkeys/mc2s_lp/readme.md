# mc2s lp (a bit keys)

42-key (3x6+3) low-profile split, ATmega32U4 (Atmel DFU), handedness on E6
(HIGH = left), serial on D3.

Not in upstream QMK; ported from the old `abitkeys/mc2s_lp/rev1` (info.json +
rev1.h LAYOUT macro) to a single `keyboard.json` with a `LAYOUT_split_3x6_3`,
kept under `tcy/other/` so it never clashes with upstream.

* Build page: https://abitkeys.com/mc2slp/build.html

    qmk compile -kb tcy/other/abitkeys/mc2s_lp -km tcy
