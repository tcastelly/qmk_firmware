// Copyright 2026 Thomas CASTELLY
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Flash the LEFT half through the RIGHT half — no adapter, no pads.
//
// Only the right half has USB. The split link is USART1 (PA9 TX / PA10 RX) on both halves, and
// USART1 is also a port of the STM32F072 ROM bootloader (AN2606 / AN3155: 8 data bits + even
// parity, baud rate auto-detected from the first byte, which must be 0x7F). So the right half can
// act as a USB-serial bridge to the left half's ROM bootloader, and the host runs `stm32flash`
// on the right half's USB serial port (VIRTSER: /dev/tty.usbmodem*).
//
// Two ways into bridge mode (right half only):
//  1. Auto-detect at power-up: before the split link sends anything, the right half sends 0x7F
//     at 115200 8E1 and checks the reply with a GET_ID command. If the left half sits in its ROM
//     bootloader (left BOOT0 held while plugging in: first flash, recovery), the right half goes
//     straight into bridge mode. Otherwise the split link starts as usual (~50 ms later).
//  2. FLASH_LEFT keycode (QK_KB_0) on a running keyboard: the right half asks the left one over
//     the split link to jump into its ROM bootloader, then probes it the same way.
// Host side, once in bridge mode (the bootloader is already synced, hence -c):
//     stm32flash -c -b 115200 -w <fw>.bin -v -g 0x08000000 /dev/tty.usbmodem*
// The bridge resets the right half 10 s after the last byte went through, so the keyboard comes
// back by itself once stm32flash has finished (-g starts the new left firmware).
//
// The bridge runs instead of keyboard_task (no matrix scan, no split traffic, no keyboard) and
// reads the CDC endpoints directly: QMK's virtser_task() only forwards full 16-byte packets and
// silently drops the short ones stm32flash sends.

#include "quantum.h"
#include "hal.h"
#include "bootloader.h"
#include "transactions.h"
#include "usb_main.h"
#include "usb_driver.h"
#include "usb_endpoints.h"
#include "usb_descriptor.h"
#include "serial_protocol.h"

#define FLASH_LEFT QK_KB_0

#ifndef FLASH_LEFT_BAUD
#    define FLASH_LEFT_BAUD 115200
#endif
#ifndef FLASH_LEFT_IDLE_RESET_MS
#    define FLASH_LEFT_IDLE_RESET_MS 10000 // > the longest flash erase (128 KB page erase ~2.5 s)
#endif

#define BL_ACK 0x79
#define BL_NACK 0x1F
#define BL_SYNC 0x7F

extern usb_endpoint_in_t  usb_endpoints_in[USB_ENDPOINT_IN_COUNT];
extern usb_endpoint_out_t usb_endpoints_out[USB_ENDPOINT_OUT_COUNT];

static const SerialConfig bootloader_uart_cfg = {
    .speed = FLASH_LEFT_BAUD,
    .cr1   = USART_CR1_PCE | USART_CR1_M0, // 9-bit frame = 8 data + parity, even parity (PS = 0)
    .cr2   = 0,                            // 1 stop bit
    .cr3   = 0,
};

typedef enum { FL_IDLE, FL_BOOT_PROBE_DONE, FL_REQUESTED } fl_state_t;
static fl_state_t fl_state         = FL_IDLE;
static uint32_t   fl_request_time  = 0;
static bool       fl_left_jump_req = false; // left half: master asked for the bootloader

static inline bool is_right_half(void) {
    return !is_keyboard_left();
}

/* Swap USART1 to a new config without a glitch on TX: a low pulse before the 0x7F would be taken
 * as the bootloader's sync byte and set a wrong baud rate. TX is held high as a plain GPIO while
 * the USART is stopped and restarted. */
static void uart_hold_tx_high(void) {
    palSetLine(SERIAL_USART_TX_PIN);
    palSetLineMode(SERIAL_USART_TX_PIN, PAL_MODE_OUTPUT_PUSHPULL);
}

static void uart_start_bootloader_cfg(void) {
    uart_hold_tx_high();
    sdStop(&SERIAL_USART_DRIVER);
    sdStart(&SERIAL_USART_DRIVER, &bootloader_uart_cfg);
    palSetLineMode(SERIAL_USART_RX_PIN, PAL_MODE_ALTERNATE(SERIAL_USART_RX_PAL_MODE) | PAL_STM32_PUPDR_PULLUP);
    palSetLineMode(SERIAL_USART_TX_PIN, PAL_MODE_ALTERNATE(SERIAL_USART_TX_PAL_MODE) | PAL_OUTPUT_TYPE_PUSHPULL | PAL_OUTPUT_SPEED_HIGHEST);
}

static void uart_restore_split_cfg(void) {
    uart_hold_tx_high();
    sdStop(&SERIAL_USART_DRIVER);
    serial_transport_driver_master_init(); // QMK's own pin setup + sdStart with the split config
}

static void uart_flush_rx(void) {
    while (sdGetTimeout(&SERIAL_USART_DRIVER, TIME_IMMEDIATE) >= 0) {
    }
}

static bool uart_expect(uint8_t value, uint16_t timeout_ms) {
    msg_t c = sdGetTimeout(&SERIAL_USART_DRIVER, TIME_MS2I(timeout_ms));
    return c == value;
}

/* Is the left half's ROM bootloader listening? Sync with 0x7F, then confirm with GET_ID so random
 * bytes from a running left firmware can never be mistaken for the bootloader. Leaves the
 * bootloader synced and idle, ready for `stm32flash -c`. */
static bool left_bootloader_present(uint16_t total_ms) {
    uint32_t start = timer_read32();
    do {
        uart_flush_rx();
        sdPut(&SERIAL_USART_DRIVER, BL_SYNC);
        msg_t c = sdGetTimeout(&SERIAL_USART_DRIVER, TIME_MS2I(20));
        /* ACK = just synced. NACK = it was already synced and took 0x7F as a bad command. */
        if (c == BL_ACK || c == BL_NACK) {
            uart_flush_rx();
            const uint8_t get_id[] = {0x02, 0xFD};
            sdWrite(&SERIAL_USART_DRIVER, get_id, sizeof(get_id));
            if (uart_expect(BL_ACK, 20) && uart_expect(0x01, 20)) { // N = 1 -> 2 PID bytes
                bool pid_ok = sdGetTimeout(&SERIAL_USART_DRIVER, TIME_MS2I(20)) >= 0 && sdGetTimeout(&SERIAL_USART_DRIVER, TIME_MS2I(20)) >= 0;
                if (pid_ok && uart_expect(BL_ACK, 20)) {
                    return true;
                }
            }
        }
        wait_ms(10);
    } while (timer_elapsed32(start) < total_ms);
    return false;
}

static void bridge_loop(void) __attribute__((noreturn));
static void bridge_loop(void) {
    usb_endpoint_in_t  *in  = &usb_endpoints_in[USB_ENDPOINT_IN_CDC_DATA];
    usb_endpoint_out_t *out = &usb_endpoints_out[USB_ENDPOINT_OUT_CDC_DATA];
    uint8_t             buf[CDC_EPSIZE];
    bool                traffic = false;
    uint32_t            last    = timer_read32();

    uart_flush_rx();
    while (true) {
        usb_event_queue_task();
        if (USB_DRIVER.state == USB_ACTIVE) {
            /* host -> left bootloader (any packet size) */
            size_t n = ibqReadTimeout(&out->ibqueue, buf, sizeof(buf), TIME_IMMEDIATE);
            if (n > 0) {
                sdWrite(&SERIAL_USART_DRIVER, buf, n);
                traffic = true;
                last    = timer_read32();
            }
            /* left bootloader -> host */
            n = sdReadTimeout(&SERIAL_USART_DRIVER, buf, sizeof(buf), TIME_IMMEDIATE);
            if (n > 0) {
                usb_endpoint_in_send(in, buf, n, TIME_MS2I(100), false);
                traffic = true;
                last    = timer_read32();
            }
        }
        if (traffic && timer_elapsed32(last) > FLASH_LEFT_IDLE_RESET_MS) {
            soft_reset_keyboard(); // back to a normal keyboard; the left half runs its new firmware
        }
    }
}

/* Runs instead of keyboard_task() (weak in quantum/main.c). */
void protocol_keyboard_task(void) {
    if (is_keyboard_master() && is_right_half()) {
        if (fl_state == FL_IDLE) {
            /* First task of the right half: nothing has been sent on the split link yet. */
            fl_state = FL_BOOT_PROBE_DONE;
            uart_start_bootloader_cfg();
            if (left_bootloader_present(60)) {
                bridge_loop();
            }
            uart_restore_split_cfg();
        } else if (fl_state == FL_REQUESTED && timer_elapsed32(fl_request_time) > 200) {
            /* FLASH_LEFT: the left half is rebooting into its ROM bootloader. */
            fl_state = FL_BOOT_PROBE_DONE;
            uart_start_bootloader_cfg();
            if (left_bootloader_present(1500)) {
                bridge_loop();
            }
            uart_restore_split_cfg(); // left did not answer: keep going as a keyboard
            return;
        }
    }
    if (fl_state != FL_REQUESTED) {
        keyboard_task();
    }
}

/* Left half: RPC from the master. Answer first, jump to the bootloader from housekeeping. */
static void flash_left_slave_handler(uint8_t in_len, const void *in_data, uint8_t out_len, void *out_data) {
    fl_left_jump_req = true;
}

void keyboard_pre_init_kb(void) {
    transaction_register_rpc(RPC_ID_KB_FLASH_LEFT, flash_left_slave_handler);
    keyboard_pre_init_user();
}

void housekeeping_task_kb(void) {
    if (fl_left_jump_req && !is_keyboard_master()) {
        wait_ms(20); // let the RPC reply finish on the wire
        bootloader_jump();
    }
    housekeeping_task_user();
}

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    if (keycode == FLASH_LEFT) {
        if (record->event.pressed && is_keyboard_master() && is_right_half() && fl_state != FL_REQUESTED) {
            const uint8_t token = 0xB0;
            if (transaction_rpc_send(RPC_ID_KB_FLASH_LEFT, sizeof(token), &token)) {
                clear_keyboard();
                fl_request_time = timer_read32();
                fl_state        = FL_REQUESTED;
            }
        }
        return false;
    }
    return process_record_user(keycode, record);
}
