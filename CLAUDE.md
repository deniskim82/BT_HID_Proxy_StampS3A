# BT_HID_Proxy_StampS3A — project notes

BLE keyboard → native USB HID proxy ported from `BT_HID_Proxy` to a single
**M5Stamp-S3A** module. ESP32-S3 (NimBLE) acts as a BLE HID host and relays
input directly to a PC over its built-in USB-OTG port via TinyUSB — no external
CH9329 chip required.

```
[BLE keyboard] --(BLE/HOGP)--> [M5Stamp-S3A: NimBLE + TinyUSB HID] --(USB)--> [PC]
```

## Hardware (M5Stamp-S3A)

- Board: **M5Stamp-S3A** (`ESP32-S3FN8`, 240 MHz dual-core LX7, 8 MB Flash, no PSRAM).
- Native USB-OTG: built-in USB Type-C port (GPIO19 D-, GPIO20 D+). Configured as
  a **pure USB HID** device (no CDC/MSC) for driverless OS and BIOS/KVM support:
  - Interface 0: Standard Boot Keyboard (8-byte boot report + host LED `SET_REPORT`).
  - Interface 1: Consumer Control (16-bit usage) + System Control (Power/Sleep/Wake).
- Button: **G0 (`GPIO_NUM_0`)**, active LOW. Short press dumps diagnostic log to
  UART0; 5 s long press enters BLE pairing mode.
- RGB LED: **WS2812B-2020** on **`GPIO_NUM_21`**.
  - **Stamp-S3A power switch (`GPIO_NUM_38`)**: Stamp-S3A gates the RGB LED supply
    behind an electronic switch on GPIO38. `led_status_init()` drives GPIO38 HIGH
    before transmitting RMT data; without this the LED remains dark.
- Debug Console: **UART0 (`TX=GPIO43`, `RX=GPIO44`, 115200 8-N-1)**. Because
  USB-OTG is dedicated to TinyUSB HID, the ESP32-S3 USB-Serial/JTAG console is
  disabled during normal operation.
- Entering download mode for flashing: hold **G0** while plugging in USB Type-C,
  then release G0.

## Architecture (ported as-is from BT_HID_Proxy)

- `ble_hid_host.c`, `hid_parser.c`, `key_state.c`, `storage.c`, `diag.c` carry
  over unchanged from `BT_HID_Proxy`.
- `ch9329.c` is replaced by `usb_hid.c` (using `espressif/esp_tinyusb`).
  - Single-writer TX queue (`usb_hid_tx` task) keeps BLE callbacks non-blocking.
  - Endpoint readiness is signaled via `tud_hid_report_complete_cb()`.
  - Host Caps/Num/Scroll LED state arrives directly via `tud_hid_set_report_cb()`
    (no periodic polling needed); cached state is pushed to newly connected BLE
    keyboards after `LED_SYNC_AFTER_CONNECT_MS`.
  - USB remote wakeup (`tud_remote_wakeup()`) is triggered on key activity while
    the USB bus is suspended.

## Known ceilings (carried over from initial port)

- **6 keys maximum to the PC** in the current initial port: `key_state.c` and
  Interface 0 still emit a standard 8-byte USB boot report. Lifting this to full
  NKRO (or adding mouse / multi-device support) is deferred for separate review.
- **~125 Hz input ceiling** from BLE (7.5 ms minimum connection interval).

## Build

ESP-IDF v5.1.x (CI pins v5.1.2).

```bash
idf.py set-target esp32s3
idf.py build
```

Note: ESP32-S3 bootloader flash offset is **`0x0`** (not `0x1000` as on ESP32).
`sdkconfig.defaults` changes do not apply to an existing `sdkconfig`; delete
`sdkconfig` and rebuild when defaults change.
