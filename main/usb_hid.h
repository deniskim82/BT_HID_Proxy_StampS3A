/**
 * @file usb_hid.h
 * @brief Native ESP32-S3 USB HID device driver (TinyUSB)
 *
 * Replaces the CH9329 UART-to-USB HID bridge on M5Stamp-S3A (ESP32-S3FN8).
 *
 * Design:
 *  - Exposes two pure HID interfaces (no CDC/MSC, driverless on all OSes):
 *      Interface 0: Standard Boot Keyboard (8-byte boot report + LED output)
 *      Interface 1: Consumer Control (media/browser/app) + System Control
 *  - All outgoing HID reports go through a single dedicated TX task fed by a
 *    queue, keeping the BLE notification hot path strictly non-blocking.
 *  - Host LED state (Num/Caps/Scroll) is pushed directly by the PC via USB
 *    HID SET_REPORT and delivered through the registered callback.
 */

#ifndef USB_HID_H
#define USB_HID_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief LED status callback
 * @param led_status Bit0=NumLock, Bit1=CapsLock, Bit2=ScrollLock
 */
typedef void (*usb_hid_led_cb_t)(uint8_t led_status);

/**
 * @brief Initialize TinyUSB HID device stack and start TX task
 */
esp_err_t usb_hid_init(void);

/**
 * @brief Stop TX task and release resources
 */
void usb_hid_deinit(void);

/**
 * @brief Queue an 8-byte boot keyboard report [mod, 0, k1..k6] for sending.
 *
 * Non-blocking; duplicate reports are suppressed by the TX task.
 * Safe to call from any task.
 */
esp_err_t usb_hid_send_keyboard_report(const uint8_t data[8]);

/**
 * @brief Queue an all-zero keyboard report and reset duplicate suppression.
 *
 * Guarantees a release report actually goes out on USB even if the last
 * sent report was already empty.
 */
esp_err_t usb_hid_release_all_keys(void);

/**
 * @brief Forward the currently pressed consumer-page usages (media, browser,
 *        and application keys).
 *
 * Pass count 0 to release.
 */
esp_err_t usb_hid_send_consumer_usages(const uint16_t *usages, int count);

/**
 * @brief Forward system control usages (Power 0x81, Sleep 0x82, Wake 0x83).
 *
 * Pass count 0 to release.
 */
esp_err_t usb_hid_send_system_usages(const uint16_t *usages, int count);

/**
 * @brief Register callback invoked when the host PC's LED state changes.
 */
void usb_hid_set_led_callback(usb_hid_led_cb_t cb);

/**
 * @brief Return the most recent LED bitmask received from the USB host.
 *
 * Useful when a BLE keyboard connects after USB enumeration has already
 * delivered the host's current Caps/Num/Scroll state.
 */
uint8_t usb_hid_get_led_status(void);

/**
 * @brief True if the host has sent at least one LED SET_REPORT.
 */
bool usb_hid_has_led_status(void);

/**
 * @brief True if USB is currently mounted (enumerated) by the host PC.
 */
bool usb_hid_is_mounted(void);

/**
 * @brief True if the USB bus is currently suspended by the host PC.
 */
bool usb_hid_is_suspended(void);

/**
 * @brief Poll and log any USB mount/suspend state changes to diagnostics.
 */
void usb_hid_check_state(void);

bool usb_hid_is_ready(void);

#ifdef __cplusplus
}
#endif

#endif /* USB_HID_H */
