# BT_HID_Proxy_StampS3A — project notes

BLE keyboard → native USB HID proxy ported from `BT_HID_Proxy` to a single
**M5Stamp-S3A** module. ESP32-S3 (NimBLE) acts as a BLE HID host and relays
input directly to a PC over its built-in USB-OTG port via TinyUSB — no external
CH9329 chip required.

```
[BLE keyboard] --(BLE/HOGP)--> [M5Stamp-S3A: NimBLE + TinyUSB HID] --(USB)--> [PC]
```

## Supported Boards (single codebase via `boards/*.defaults` + `main/Kconfig.projbuild`)

| Board | Preset | SoC / Flash | Button | RGB LED | LED Order | LED Power Pin |
|---|---|---|---|---|---|---|
| **M5Stamp-S3A** | `boards/m5stamp_s3a.defaults` | ESP32-S3FN8 / 8 MB | `GPIO0` | `GPIO21` (WS2812B-2020) | GRB | `GPIO38` (HIGH) |
| **Waveshare ESP32-S3-Zero (RGB)** | `boards/waveshare_s3_zero.defaults` | ESP32-S3FH4R2 / 4 MB | `GPIO0` | `GPIO21` (WS2812B-0807) | RGB | None (`-1`) |
| **Tenstar ESP32-S3-Zero (GRB)** | `boards/tenstar_s3_zero.defaults` | ESP32-S3FH4R2 / 4 MB | `GPIO0` | `GPIO21` (WS2812B) | GRB | None (`-1`) |

Common hardware across all supported boards:
- Native USB-OTG: built-in USB Type-C port (GPIO19 D-, GPIO20 D+). Pure USB HID
  (no CDC/MSC) for driverless OS and BIOS/KVM support:
  - Interface 0: Standard Boot Keyboard (8-byte boot report + host LED `SET_REPORT`).
  - Interface 1: Consumer Control (16-bit usage) + System Control (Power/Sleep/Wake).
- Button: **G0 / BOOT (`GPIO_NUM_0`)**, active LOW. Short press dumps diagnostic
  log to UART0; 5 s long press enters BLE pairing mode.
- Debug Console: **UART0 (`TX=GPIO43`, `RX=GPIO44`, 115200 8-N-1)**. Because
  USB-OTG is dedicated to TinyUSB HID, the ESP32-S3 USB-Serial/JTAG console is
  disabled during normal operation.
- Entering download mode for flashing: hold **G0 / BOOT** while plugging in
  USB Type-C (or hold BOOT and tap RESET on ESP32-S3-Zero boards).

## Architecture (ported as-is from BT_HID_Proxy)

- `ble_hid_host.c`, `hid_parser.c`, `key_state.c`, `storage.c`, `diag.c` carry
  over from `BT_HID_Proxy` (with initial `BLE_HID_STATE_IDLE` notification fix).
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

ESP-IDF v5.1.x (CI pins v5.1.2). GitHub Actions builds all supported boards in
parallel and outputs both a single merged binary (`bt_hid_proxy_<board>_merged.bin`
at `0x0`) and individual binaries.

```bash
# M5Stamp-S3A (8 MB Flash, GRB, LED power on GPIO38)
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/m5stamp_s3a.defaults" set-target esp32s3 build

# Waveshare ESP32-S3-Zero (4 MB Flash, RGB, no LED power pin)
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare_s3_zero.defaults" set-target esp32s3 build

# Tenstar ESP32-S3-Zero (4 MB Flash, GRB, no LED power pin)
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/tenstar_s3_zero.defaults" set-target esp32s3 build
```

Note: ESP32-S3 bootloader flash offset is **`0x0`** (not `0x1000` as on ESP32).
`sdkconfig.defaults` changes do not apply to an existing `sdkconfig`; delete
`sdkconfig` and rebuild when switching boards or changing defaults.
