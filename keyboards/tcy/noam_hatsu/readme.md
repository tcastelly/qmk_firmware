# tcy/noam_hatsu

Handwired Dactyl-style split (52 keys) on a Helios (RP2040) per half, right
half is the USB/master side, serial on GP1.

Per half: 3x6 alphas, 2 keys under them, a 4-key thumb cluster and 2 extra
keys. The matrix is scrambled by the wiring (see `doc/`); `LAYOUT` in
`keyboard.json` lists the keys in physical order:

    L00..L05  R00..R05      row 0 (left to right)
    L10..L15  R10..R15      row 1
    L20..L25  R20..R25      row 2
    LB0 LB1   RB0 RB1       keys under the alphas
    LT0..LT3  RT0..RT3      thumb clusters
    LE0 LE1   RE0 RE1       extra keys

Build (keymap lives in qmk_userspace):

    qmk compile -kb tcy/noam_hatsu -km tcy

## Bootloader

* **Bootmagic reset**: hold `LT0` (left, matrix 0,0) or `RT3` (right, matrix 4,0) while plugging in that half
* **Physical reset button**: double-tap reset on the Helios
* **Keycode in layout**: `QK_BOOT` (shared `_ADJUST` layer), or hold LOWER/RAISE 5s
