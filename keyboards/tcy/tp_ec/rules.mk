SERIAL_DRIVER = usart

# Flash the left half through the right one (USB serial bridge to the left's ROM bootloader on the
# split link), see flash_left.c. VIRTSER only provides the USB CDC port; flash_left.c drives it.
VIRTSER_ENABLE = yes
SRC += flash_left.c

# NOTE: every keymap must set VIA_ENABLE = yes. The cipulot common driver's
# ec_board.c registers via_cmd_slave_handler (defined in via_ec.c) for every
# SPLIT_KEYBOARD build, so a VIA-less keymap fails to link — and the EC
# per-key calibration is done through VIA anyway. (QMK lint forbids enabling
# VIA at keyboard level, hence per-keymap.)
