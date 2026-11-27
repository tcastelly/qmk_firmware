# Corne EC F072

Custom split 3x6+3 (42-key, Corne layout) **electrostatic capacitive** keyboard.
One STM32F072CBT6 per half, both halves electrically identical and running the
**same firmware image** (handedness strap on C13). Firmware side it is a thin
wrapper around the unmodified **cipulot common EC driver**
(`keyboards/tcy/other/cipulot/common`), so it rides qmk master and gets Cipulot's VIA
per-key calibration (APC / Rapid Trigger, bottoming calibration, SOCD) for free.

Hardware topology per half (same electrical design as ssbb/tako rev0 and
cipulot ec_split_60):

- 4 drive (row) lines strobed by GPIO
- 6 sense (column) pads into one **74HC4051** 8:1 analog mux
- **OPA350** rail-to-rail op-amp buffering the peak-hold cap into the ADC
- one discharge pin resetting the peak-hold cap between reads

## Pinout (both halves identical)

| Function | Pins |
|---|---|
| Rows (drive) | B12, B13, B14, B15 |
| AMUX select S0/S1/S2 | B3, B4, B5 |
| AMUX enable (active low) | B0 |
| Discharge | A2 |
| ADC in (op-amp out) | A3 (ADC1_IN3) |
| Split UART full duplex | A9 (TX) → other half RX, A10 (RX) ← other half TX (AF1, crossed in the cable) |
| Handedness strap | C13 — **high = left, low = right** |
| USB | A11/A12 (crystal-less, HSI48) |
| SWD | A13/A14 |
| **Sacrificed** (dummy row padding, gets strobed — leave unconnected) | B2 |

Reserved for later peripherals (users/tcy conventions, already enabled in
halconf/mcuconf): **I2C1** B6/B7 (trackpad), **SPI1** A4–A7 (PMW3360 trackball),
**A8** TIM1_CH1 (piezo). Still free: A0, A1, A15, B1, B8, B9, B10, B11, F0, F1,
C14, C15.

`AMUX_0_COL_CHANNELS` in `config.h` is a straight 0–5 mapping — reorder it to
match the PCB routing instead of fighting the router.

## Build

VIA is always on (the split RPC handler lives in the driver's `via_ec.c`).

```bash
cd ~/Documents/dev/workspaces/qmk/qmk_userspace
qmk compile -j 0 -kb tcy/tp_ec -km tcy       # shared users/tcy keymap
qmk compile -j 0 -kb tcy/tp_ec -km default
```

Both halves run the same `.bin`.

## Flashing

Only the **right** half has USB (the left half's USB-C is the split link: USART1 on D+/D-). The
right half flashes the left one through the link cable (`flash_left.c`): it bridges a USB serial
port (`/dev/tty.usbmodem*`, VIRTSER) to the left half's STM32 ROM bootloader on USART1
(115200 baud, 8E1). Host tools: `qmk`, `stm32flash` (`brew install stm32flash`).

**Right half**: `qmk flash -kb tcy/tp_ec -km tcy` (DFU). First time / no firmware: hold the right
BOOT0 while plugging in. Afterwards `QK_BOOT`.

**Left half, first time (or recovery)**:
1. Connect both halves with the link cable, hold **both BOOT0** buttons (or only the left one if
   the right half already runs this firmware) and plug the right half into the computer.
2. If the right half was in DFU: `qmk flash` it. When its firmware starts, it finds the left half's
   bootloader (sends 0x7F + GET_ID on the link before any split traffic) and enters **bridge mode**
   by itself — the keyboard does nothing in this mode.
3. `stm32flash -c -b 115200 -w tcy_tp_ec_tcy.bin -v -g 0x08000000 /dev/tty.usbmodem*`
   (`-c`: the bridge already synced the bootloader).
4. 10 s after the last byte, the right half resets itself and both halves run as a keyboard.

**Left half, later updates** (everything connected, no button): press **`QK_KB_0`** (bind it on a
right-half key; in VIA use the "Any" key with `0x7E00`). The right half asks the left one to jump
into its ROM bootloader, then enters bridge mode; then step 3 and 4 above. If the left half does
not answer within 1.5 s the keyboard just carries on.

## Calibration

Same Cipulot EC menus as the official boards, but this keyboard is **not in VIA's list**
(own VID/PID `0xFEED`/`0xEC42`, not Cipulot's `0x6369`), so VIA needs the definition once:

1. usevia.app → Settings → enable **Show Design tab** → Design → **Load** `via.json` (this folder).
   (Chrome/Edge: WebHID; the definition stays stored in the browser.)
2. Configure tab → **Switch Configuration**: actuation mode (APC / Rapid Trigger) + thresholds
   (applied live, "Save" writes them to EEPROM), **Calibration**: start bottoming calibration,
   press every key fully, stop (saves); noise floor calibration (all keys released); print/clear
   calibration data (printed on the console: `qmk console`). **SOCD**: 4 key pairs.
3. Keymap tab: `Flash left` (custom keycode `QK_KB_0`) for the left-half update, see Flashing.

`via.json` = Cipulot's `ec_split_60` "Switch Configuration" + "SOCD" menus (the-via/keyboards,
v3/cipulot) — same value ids as `common/via_ec.c` (1-23) — plus a noise-floor button (id 9). The
other menus of the official file (Tap Dance, Combos, DKS, Controller, QMK Settings, System) need
Cipulot's newer firmware and are left out. Do **not** load a Hybrid Kenban de Go definition: its
firmware (`via_hybrid.c`) has an extra "switch type" id 12, so every SOCD id is shifted by one.
Values are sent to both halves (split RPC) and persist in the emulated EEPROM (wear-leveled MCU
flash, 8 KB backing store at the top of the 128 KB).
