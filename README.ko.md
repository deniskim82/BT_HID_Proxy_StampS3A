# BT_HID_Proxy_StampS3A

![Build Status](https://github.com/deniskim82/BT_HID_Proxy_StampS3A/actions/workflows/build.yml/badge.svg)

**M5Stamp-S3A (ESP32-S3)** 단일 모듈로 동작하는 BLE 키보드 → 네이티브 USB HID 변환기입니다. [BT_HID_Proxy](https://github.com/deniskim82/BT_HID_Proxy)(M5Stamp Pico + CH9329)에서 포팅되었습니다.

*[English version](README.md)* · *[일반 사용자 매뉴얼 (사용설명서)](docs/USER_MANUAL.ko.md)*

## 개요

기존 M5Stamp Pico + CH9329(UART-to-USB HID) 2칩 구성을 **M5Stamp-S3A 모듈 하나**로 대체합니다. ESP32-S3가 NimBLE로 BLE 키보드(HOGP)에 연결하고, 자체 내장된 USB-OTG 포트(TinyUSB)로 PC에 드라이버 없는 순수 USB HID 키보드로 직접 인식됩니다.

```
[BLE 키보드] ---(BLE / HOGP)---> [M5Stamp-S3A: NimBLE + TinyUSB HID] ---(USB HID)---> [PC]
```

> **참고:** ESP32-S3는 BLE 5.0 전용 칩이며, 이 펌웨어 역시 BLE(NimBLE) 전용입니다. 클래식 블루투스 키보드는 지원하지 않습니다.

## 하드웨어

단일 소스코드에서 보드 프리셋(`boards/*.defaults`)을 통해 아래 지원 보드용 펌웨어를 함께 빌드합니다.

| 보드 | SoC / Flash | 버튼 | RGB LED | 색상 순서 | LED 전원 핀 |
|---|---|---|---|---|---|
| **[M5Stamp-S3A](https://docs.m5stack.com/en/core/Stamp-S3A)** | `ESP32-S3FN8` / 8 MB | `GPIO0` (G0) | `GPIO21` (WS2812B-2020) | GRB | `GPIO38` (HIGH) |
| **[Waveshare ESP32-S3-Zero](https://www.waveshare.com/wiki/ESP32-S3-Zero)** (RGB) | `ESP32-S3FH4R2` / 4 MB | `GPIO0` (BOOT) | `GPIO21` (WS2812B-0807) | RGB | 없음 (상시 전원) |
| **Tenstar / ESP32-S3-Zero 호환 보드** (GRB) | `ESP32-S3FH4R2` / 4 MB | `GPIO0` (BOOT) | `GPIO21` (WS2812B) | GRB | 없음 (상시 전원) |

> **참고 (ESP32-S3-Zero LED 색상 순서):** 정품 Waveshare ESP32-S3-Zero는 보통 **RGB** 순서를, Tenstar 호환 보드(및 일부 생산 배치)는 **GRB** 순서를 사용합니다. 연결 시 초록색 대신 빨간색이 켜지는 등 R↔G가 뒤바뀌어 보이면, 코드 수정 없이 `waveshare_s3_zero`(RGB) ↔ `tenstar_s3_zero`(GRB) 중 다른 쪽 펌웨어를 플래싱하면 바로 해결됩니다.

공통 사항:
- 내장 USB-OTG: USB Type-C 포트 (`GPIO19` D-, `GPIO20` D+)
- 디버그 콘솔: **UART0** (`TX=GPIO43`, `RX=GPIO44`, 115200 8-N-1)

### 필요한 부품
- 지원 ESP32-S3 보드 × 1 (M5Stamp-S3A, Waveshare ESP32-S3-Zero, 또는 Tenstar ESP32-S3-Zero)
- 데이터 전송이 가능한 USB Type-C 케이블 × 1
- BLE 키보드 × 1

별도의 CH9329 모듈이나 외부 배선이 필요 없습니다.

## 주요 기능

- **단일 칩 네이티브 USB HID (TinyUSB)**: CDC/MSC 없이 순수 HID 인터페이스 2개만 노출하여 모든 OS·BIOS/UEFI·KVM에서 드라이버 없이 동작합니다.
  - **인터페이스 0**: 표준 Boot Keyboard (8바이트 부트 리포트 + 호스트 LED `SET_REPORT` 수신)
  - **인터페이스 1**: Consumer Control (16비트 HID Usage — 볼륨, 음소거, 미디어, 브라우저, 밝기, 앱 단축키) + System Control (전원/절전/깨우기)
- **USB Remote Wakeup**: PC가 절전(USB Suspend) 상태일 때 키를 누르면 PC를 깨웁니다.
- **즉시 LED 상태 동기화**: CH9329 폴링 없이 PC가 보내는 USB HID `SET_REPORT`를 즉시 받아 BLE 키보드의 Caps/Num/Scroll Lock LED에 반영합니다.
- **기존 BT_HID_Proxy 코어 그대로 유지**: NimBLE HOGP 호스트, HID 리포트 맵 파서, 6KRO/NKRO 병합(`key_state`), NVS 본딩 유지, 패스키 없는 Just Works(LESC 암호화) 페어링, 비블로킹 TX 큐 구조 유지.

## 사용 방법

### 평소 사용
1. 보드를 USB Type-C 케이블로 PC에 연결합니다.
2. 부팅 직후 흰색 LED가 짧게 1회 깜빡이고, PC에 USB 키보드로 인식된 뒤 NVS에 저장된 BLE 키보드에 자동 재연결합니다.

### 새 키보드 페어링
1. BLE 키보드를 페어링 모드로 전환합니다.
2. 보드의 **G0 / BOOT 버튼**을 **5초 이상** 길게 누릅니다.
3. 약 6초간 탐색 후 신호가 가장 강한 키보드와 패스키 없이 자동 페어링되며, 기존 페어링 정보를 대체합니다.

### 상태 표시등 (RGB LED)

| 상태 | 설명 | LED 패턴 |
|------|------|----------|
| IDLE | 저장된 페어링 없음 | 주황색 느린 점멸 (1초) |
| SCANNING | 페어링된 키보드 탐색 중 | 파란색 느린 점멸 (1초) |
| PAIRING | 페어링 모드 | 파란색 빠른 점멸 (200ms) |
| CONNECTING | 연결 수립 중 | 파란색 상시 점등 |
| CONNECTED | 정상 입력 전달 중 | 초록색 은은한 상시 점등 |
| ERROR | 연결 오류 (자동 재시도) | 빨간색 빠른 점멸 (200ms) |

## 빌드 및 플래싱

### 다운로드 모드 진입 방법 (중요)

이 펌웨어는 ESP32-S3의 내장 USB 포트를 **순수 USB HID 전용**으로 사용하므로, 정상 동작 중에는 PC에 시리얼(COM/ttyACM) 포트가 나타나지 않습니다. USB Type-C로 새 펌웨어를 올릴 때는 다음 순서로 ROM 다운로드 모드에 진입하세요:

1. 보드의 USB 케이블을 분리합니다.
2. **G0 / BOOT 버튼 (`GPIO0`)**을 누른 상태를 유지합니다.
3. 버튼을 누른 채로 PC에 USB Type-C를 연결한 뒤 버튼에서 손을 뗍니다. *(ESP32-S3-Zero 계열은 USB가 연결된 상태에서 BOOT를 누른 채 RESET을 짧게 눌러도 진입합니다.)*

그러면 PC에 시리얼 포트(Linux `/dev/ttyACM0`, macOS `/dev/cu.usbmodem*`, Windows `COMx`)가 잡힙니다.

### 방법 1: Releases에서 미리 빌드된 펌웨어 사용 (권장)

1. [Releases](https://github.com/deniskim82/BT_HID_Proxy_StampS3A/releases) 페이지에서 사용 중인 보드(**M5Stamp-S3A**, **Waveshare ESP32-S3-Zero (RGB)**, 또는 **Tenstar ESP32-S3-Zero (GRB)**)에 맞는 파일을 다운로드합니다.

   **어떤 파일을 받아야 하나요?**
   - **`bt_hid_proxy_<보드>_merged.bin`** *(웹 플래셔·간편 설치용 — 권장)*
     부트로더·파티션 테이블·앱이 하나로 합쳐진 통합 파일입니다. **압축을 풀 필요 없이 이 파일 1개만** 받아 웹 플래셔(또는 `esptool.py`)에서 **오프셋 `0x0`**으로 바로 올리면 끝납니다.
   - **`bt_hid_proxy_<보드>-<버전>.zip`** *(스크립트·수동 플래싱용)*
     Linux/Mac용 자동 플래시 스크립트(`flash.sh`), 통합 바이너리, 개별 바이너리 3종(`bootloader.bin`, `partition-table.bin`, `bt_hid_proxy.bin`), 디버그 심볼(`.elf`), `README.txt`가 모두 들어 있습니다. 압축을 풀고 `./flash.sh /dev/ttyACM0`으로 실행하면 됩니다.

   *(정식 릴리즈 전 `main` 브랜치의 테스트 빌드는 [Actions](https://github.com/deniskim82/BT_HID_Proxy_StampS3A/actions) 탭에서 받을 수 있습니다.)*

2. 위 안내대로 다운로드 모드에 진입한 뒤 편한 방법으로 플래싱합니다:
   - **웹 플래셔 (가장 간단)**: `bt_hid_proxy_<보드>_merged.bin` 파일 선택 → 오프셋 **`0x0`** 지정 → 플래싱
   - **터미널 `esptool.py` 직접 실행 (Windows/Linux/Mac, 단일 파일)**:
     ```bash
     esptool.py --chip esp32s3 --port <포트> --baud 460800 \
       --before default_reset --after hard_reset write_flash -z \
       --flash_mode dio --flash_freq 80m --flash_size detect \
       0x0 bt_hid_proxy_<보드>_merged.bin
     ```
   - **`.zip` 패키지 스크립트 실행 (Linux/Mac)**:
     ```bash
     chmod +x flash.sh
     ./flash.sh /dev/ttyACM0
     ```
3. 완료 후 USB 케이블을 뺐다 다시 꽂으면(또는 `RESET`) USB HID 모드로 부팅됩니다.

### 방법 2: 직접 빌드

**준비물:** [ESP-IDF v5.1.x](https://docs.espressif.com/projects/esp-idf/en/v5.1.2/esp32s3/get-started/)

```bash
# M5Stamp-S3A
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/m5stamp_s3a.defaults" set-target esp32s3 build

# Waveshare ESP32-S3-Zero (RGB)
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare_s3_zero.defaults" set-target esp32s3 build

# Tenstar ESP32-S3-Zero (GRB)
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/tenstar_s3_zero.defaults" set-target esp32s3 build

# 플래싱
idf.py -p /dev/ttyACM0 flash
```

> 참고: 보드를 전환하거나 `sdkconfig.defaults` / `boards/*.defaults`가 바뀌었을 때는 기존 `sdkconfig`를 지우고 다시 빌드하세요.
> ESP32-S3의 부트로더 플래시 오프셋은 `0x0`입니다(기존 ESP32는 `0x1000`).

### 디버그 로그 확인 (선택)

실행 로그 및 영구 진단 로그(`diag.c`, 부팅 시 또는 G0 버튼 짧게 누를 때 출력)는 **UART0 (`TX=GPIO43`, `RX=GPIO44`, 115200 8-N-1)**로 출력됩니다. 필요 시 3.3V USB-UART 변환기를 연결해 확인할 수 있습니다.

## 프로젝트 구조

```
BT_HID_Proxy_StampS3A/
├── CMakeLists.txt                  # 프로젝트 빌드 파일
├── sdkconfig.defaults              # 공통 ESP32-S3 + NimBLE + TinyUSB HID 설정
├── partitions.csv                  # 파티션 테이블 (NVS, 앱, 진단 로그)
├── boards/
│   ├── m5stamp_s3a.defaults        # M5Stamp-S3A 프리셋 (8MB, GRB, GPIO38 LED 전원)
│   ├── waveshare_s3_zero.defaults  # Waveshare ESP32-S3-Zero 프리셋 (4MB, RGB)
│   └── tenstar_s3_zero.defaults    # Tenstar ESP32-S3-Zero 프리셋 (4MB, GRB)
├── docs/
│   └── USER_MANUAL.ko.md           # 일반 사용자용 사용설명서 (한국어)
├── main/
│   ├── CMakeLists.txt              # 컴포넌트 빌드 파일
│   ├── Kconfig.projbuild           # 보드 핀 및 LED 순서 Kconfig 메뉴
│   ├── idf_component.yml           # espressif/esp_tinyusb 의존성
│   ├── main.c                      # 진입점 및 모듈 연결
│   ├── config.h                    # 보드 핀 및 타이밍 설정
│   ├── ble_hid_host.c/h            # NimBLE 기반 BLE HID(HOGP) 호스트
│   ├── hid_parser.c/h              # HID 리포트 디스크립터 해석기
│   ├── key_state.c/h               # 키보드 부트 리포트 병합
│   ├── usb_hid.c/h                 # 네이티브 TinyUSB HID 드라이버 (키보드 + 미디어/시스템)
│   ├── storage.c/h                 # 페어링 정보 NVS 저장
│   ├── button.c/h                  # G0/BOOT 버튼 입력 처리
│   ├── led_status.c/h              # WS2812B RMT 드라이버 (GRB/RGB + 선택적 전원 제어)
│   └── diag.c/h                    # 영구 진단 링 버퍼
└── .github/workflows/
    └── build.yml                   # ESP-IDF v5.1.2 멀티 보드 CI & 릴리즈 워크플로
```

## 라이선스

MIT License — [LICENSE](LICENSE) 파일 참고.
