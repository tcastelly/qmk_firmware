# Charybdis Mini (3x6) — RP2040 (Splinky / DMCU)

Bastard Keyboards' Charybdis Mini 3x6 with an RP2040 controller and a PMW3360
trackball on the right half. Upstream QMK only ships the BlackPill and Elite-C
variants; this RP2040 variant comes from Bastard Keyboards' own fork.

Flattened copy of `bastardkb/charybdis` (charybdis.c/.h, config.h,
post_config.h, info.json) + `3x6` + the RP2040 pins, kept under `tcy/other/`
so it never clashes with upstream (see `keyboards/tcy/other/README.md` in the
userspace).

    qmk compile -kb tcy/other/bastardkb/charybdis_3x6 -km tcy
