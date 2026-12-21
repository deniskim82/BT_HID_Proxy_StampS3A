# BT_HID_Proxy_StampS3A

![Build Status](https://github.com/deniskim82/BT_HID_Proxy_StampS3A/actions/workflows/build.yml/badge.svg)

BLE Keyboard to Native USB HID Proxy for **M5Stamp-S3A (ESP32-S3)** — ported from [BT_HID_Proxy](https://github.com/deniskim82/BT_HID_Proxy).

*[한국어 문서](README.ko.md)*

## Overview

This project lets you use a BLE keyboard with any PC (including BIOS/UEFI or systems without Bluetooth) using a **single M5Stamp-S3A module**. The ESP32-S3 runs NimBLE as a BLE HID (HOGP) host and enumerates directly on the PC as a pure, driverless USB HID keyboard via its built-in USB-OTG port (TinyUSB) — replacing the original M5Stamp Pico + CH9329 two-chip setup.

```
[BLE Keyboard] ---(BLE / HOGP)---> [M5Stamp-S3A: NimBLE + TinyUSB HID] ---(USB HID)---> [PC]
```

> **Note:** This firmware is BLE-only (NimBLE stack). Classic Bluetooth keyboards
> are not supported (ESP32-S3 hardware is BLE 5.0 only).

## Hardware

A single codebase builds firmware for both boards via board presets (`boards/*.defaults`):

| Board | SoC / Flash | Button | RGB LED | Color Order | LED Power Pin |
|---|---|---|---|---|---|
| **[M5Stamp-S3A](https://docs.m5stack.com/en/core/Stamp-S3A)** | `ESP32-S3FN8` / 8 MB | `GPIO0` (G0) | `GPIO21` (WS2812B-2020) | GRB | `GPIO38` (HIGH) |
| **[Waveshare ESP32-S3-Zero](https://www.waveshare.com/wiki/ESP32-S3-Zero)** (and clones) | `ESP32-S3FH4R2` / 4 MB | `GPIO0` (BOOT) | `GPIO21` (WS2812B-0807) | RGB | None (always powered) |

Common interfaces:
- Native USB-OTG: USB Type-C port (`GPIO19` D-, `GPIO20` D+)
- Debug console: **UART0** (`TX=GPIO43`, `RX=GPIO44`, 115200 8-N-1)

### Required Components
- 1 × supported ESP32-S3 board (M5Stamp-S3A or Waveshare ESP32-S3-Zero)
- 1 × USB Type-C data cable
- 1 × BLE Keyboard

No external UART-to-USB HID chip or wiring is required for normal operation.

## Features

- **Single-chip native USB HID (TinyUSB)**: exposes two pure HID interfaces (no CDC/MSC) so the PC sees only a standard driverless keyboard:
  - **Interface 0**: Standard Boot Keyboard (8-byte boot report + host LED `SET_REPORT` output) — compatible with OS, BIOS/UEFI, and KVM switches
  - **Interface 1**: Consumer Control (16-bit HID usages — volume, mute, media, browser, brightness, app shortcuts) + System Control (Power/Sleep/Wake)
- **USB Remote Wakeup**: wakes a sleeping PC when a key is pressed while USB is suspended
- **Direct host LED state sync**: Caps/Num/Scroll Lock changes are pushed directly by the PC via USB HID `SET_REPORT` and forwarded to the BLE keyboard (no polling)
- **BLE HOGP host on NimBLE**: lightweight stack, fast auto-reconnect, NVS bond persistence, re-pairing resilience, and report map parsing (carried over from `BT_HID_Proxy`)
- **Passkey-free pairing (Just Works + LESC)**: encrypted with LE Secure Connections, no passkey entry required
- **Non-blocking hot path**: dedicated `usb_hid_tx` task and queue decouple BLE notifications from USB IN endpoint polling

## Operation

### Normal Operation
1. Plug the board directly into a PC USB port via USB Type-C
2. On power-up, the RGB LED flashes white briefly, the device enumerates as a USB HID keyboard, and loads any bonded BLE keyboard from NVS
3. Automatically reconnects and relays keystrokes, media/system keys, and Lock LED state

### Pairing a New Keyboard
1. Put your BLE keyboard into pairing mode
2. Long-press the **G0 / BOOT** button for **5+ seconds**
3. The proxy scans for ~6 s and connects to the strongest HID keyboard found
4. Pairing completes automatically (Just Works) and replaces any previous bond

### States & LED Indicators

| State       | Description                        | LED Pattern              |
|-------------|------------------------------------|--------------------------|
| IDLE        | No pairing stored                  | Slow amber blink (1 s)   |
| SCANNING    | Searching for bonded keyboard      | Slow blue blink (1 s)    |
| PAIRING     | Pairing mode, discoverable         | Fast blue blink (200 ms) |
| CONNECTING  | Establishing connection            | Solid blue               |
| CONNECTED   | Relaying keyboard input            | Solid dim green          |
| ERROR       | Connection error (auto-retry)      | Fast red blink (200 ms)  |

## Building & Flashing

### Entering Download Mode (Important)

Because this firmware dedicates the ESP32-S3's built-in USB-OTG port exclusively to **USB HID**, the default USB-Serial/JTAG port is not exposed while the firmware is running. To flash new firmware over USB Type-C:

1. Unplug the board from USB.
2. Press and hold the built-in **G0 / BOOT** button (`GPIO0`).
3. Plug the USB Type-C cable into the PC, then release the button. *(On Waveshare ESP32-S3-Zero, you can also hold BOOT and tap RESET while plugged in.)*

The board will appear as a USB serial port (e.g. `/dev/ttyACM0` on Linux, `/dev/cu.usbmodem*` on macOS, `COMx` on Windows).

### Option 1: Download Pre-built Binaries (Recommended)

1. Go to the [Actions](https://github.com/deniskim82/BT_HID_Proxy_StampS3A/actions) tab and download the artifact for your board:
   - **M5Stamp-S3A**: `bt-hid-proxy-m5stamp_s3a-...`
   - **Waveshare ESP32-S3-Zero**: `bt-hid-proxy-waveshare_s3_zero-...`
2. Enter download mode and flash using either method:
   - **Web Flasher (easiest)**: flash `bt_hid_proxy_<board>_merged.bin` at offset **`0x0`**
   - **Script (Linux/Mac)**:
     ```bash
     chmod +x flash.sh
     ./flash.sh /dev/ttyACM0
     ```
3. Unplug and replug USB to boot into USB HID mode.

### Option 2: Build from Source

**Prerequisites:** [ESP-IDF v5.1.x](https://docs.espressif.com/projects/esp-idf/en/v5.1.2/esp32s3/get-started/)

```bash
# M5Stamp-S3A
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/m5stamp_s3a.defaults" set-target esp32s3 build

# Waveshare ESP32-S3-Zero
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare_s3_zero.defaults" set-target esp32s3 build

# Flash
idf.py -p /dev/ttyACM0 flash
```

> Note: When switching boards or changing `sdkconfig.defaults` / `boards/*.defaults`, delete `sdkconfig` before rebuilding.
> ESP32-S3 bootloader flash offset is `0x0` (different from ESP32's `0x1000`).

### Console Logs (Optional)

Runtime logs and the persistent diagnostic ring buffer (`diag.c`, triggered on boot or short press of G0) are output on **UART0 (`TX=GPIO43`, `RX=GPIO44`, 115200 8-N-1)**. Connect a 3.3 V USB-UART adapter to those pins if you want to monitor logs while USB HID is active.

## Project Structure

```
BT_HID_Proxy_StampS3A/
├── CMakeLists.txt          # Project build file
├── sdkconfig.defaults      # ESP32-S3 + NimBLE + TinyUSB HID + UART0 console
├── partitions.csv          # Partition table (NVS, factory app, diag storage)
├── main/
│   ├── CMakeLists.txt      # Component build file
│   ├── idf_component.yml   # espressif/esp_tinyusb dependency
│   ├── main.c              # Application entry point / wiring
│   ├── config.h            # M5Stamp-S3A pinout & timing constants
│   ├── ble_hid_host.c/h    # BLE HID (HOGP) host on NimBLE
│   ├── hid_parser.c/h      # HID report descriptor parser
│   ├── key_state.c/h       # Composite boot report merger
│   ├── usb_hid.c/h         # Native TinyUSB HID driver (Keyboard + Consumer/System)
│   ├── storage.c/h         # NVS storage for pairing
│   ├── button.c/h          # G0 button handler
│   ├── led_status.c/h      # WS2812B RMT driver + GPIO38 LED power switch
│   └── diag.c/h            # Persistent diagnostics ring buffer
└── .github/workflows/
    └── build.yml           # ESP-IDF v5.1.2 CI build for esp32s3
```

## License

MIT License — See [LICENSE](LICENSE) file.
