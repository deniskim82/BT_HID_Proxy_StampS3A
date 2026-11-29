/**
 * @file config.h
 * @brief Global configuration for BT HID Proxy (M5Stamp-S3A port)
 *
 * Hardware: M5Stamp-S3A (ESP32-S3FN8, 8MB Flash, native USB-OTG)
 *  - Built-in button: G0 (GPIO_NUM_0, active LOW; also BOOT strapping pin)
 *  - RGB LED (WS2812B-2020): data on GPIO_NUM_21, power switch on GPIO_NUM_38
 *  - USB HID: built-in USB Type-C port (ESP32-S3 USB-OTG on GPIO19/20)
 *  - Debug console: UART0 (TX=GPIO43, RX=GPIO44)
 */

#ifndef CONFIG_H
#define CONFIG_H

#include "driver/gpio.h"

/* ============================================================================
 * Hardware Pin Configuration (M5Stamp-S3A)
 * ============================================================================ */

// Built-in user button on M5Stamp-S3A (G0, active LOW)
#define BUTTON_GPIO             GPIO_NUM_0

// Onboard RGB LED (WS2812B-2020)
// Note: Stamp-S3A gates RGB LED power via an electronic switch on GPIO38.
// GPIO38 MUST be driven HIGH before the LED can light up.
#define RGB_LED_GPIO            GPIO_NUM_21
#define RGB_LED_POWER_GPIO      GPIO_NUM_38

/* ============================================================================
 * Timing Configuration
 * ============================================================================ */

// Button long press threshold for pairing mode (milliseconds)
#define BUTTON_LONG_PRESS_MS    5000

// Pairing scan window (seconds) - collect candidates, then connect to best RSSI
#define BLE_PAIRING_SCAN_SEC    6

// Reconnect: scan-for-advertisement window (seconds)
#define BLE_RECONNECT_SCAN_SEC  8

// Reconnect: direct connection attempt timeout (milliseconds)
#define BLE_DIRECT_CONNECT_TIMEOUT_MS  4000

// Delay between reconnect cycles (milliseconds)
#define BLE_RECONNECT_DELAY_MS  500

// Delay after connecting before pushing cached host LED state to the keyboard (ms)
#define LED_SYNC_AFTER_CONNECT_MS   300

/* ============================================================================
 * Bluetooth Configuration
 * ============================================================================ */

// Pairing is always passkey-free (Just Works) - see ble_hid_host_init().
//
// There used to be a BLE_STATIC_PASSKEY here. It bought nothing: a passkey
// only protects against an active MITM as long as the attacker cannot guess
// it, and a value compiled into open-source firmware is not a secret. The
// board has a single RGB LED, so it cannot display a random per-pairing
// passkey either - which is why it now declares NO_IO and never asks for,
// nor accepts, Passkey Entry. The link is still encrypted (LE Secure
// Connections / ECDH), so passive eavesdropping remains defeated.

// Minimum RSSI to accept a keyboard in pairing mode (dBm)
#define BLE_PAIRING_RSSI_MIN    (-80)

/* ============================================================================
 * Diagnostics
 * ============================================================================ */

// Health line cadence (milliseconds) and how often it is also written to the
// persistent log. Console every minute, flash every fifth minute: the ring
// then spans days instead of hours, which is the timescale of the fault it
// exists to catch.
#define DIAG_HEALTH_TICK_MS         60000
#define DIAG_HEALTH_PERSIST_EVERY   5

// How long a connected link may go without input before the spell is recorded
// (milliseconds). Long enough that ordinary pauses at a desk are ignored.
#define DIAG_SILENT_LINK_MS         (15 * 60 * 1000)

/* ============================================================================
 * Native USB HID Configuration
 * ============================================================================ */

// Depth of the TX message queue (keyboard + consumer/system reports)
#define USB_HID_TX_QUEUE_LEN        32

// Set to 0 to disable media/system control reports (Interface 1)
#define USB_HID_ENABLE_MEDIA_KEYS   1

#endif /* CONFIG_H */
