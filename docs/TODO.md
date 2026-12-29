# TODO & 향후 개선 검토 메모

현재 최신 릴리즈(`v1.0.1`) 기준의 동작 상태를 정리하고, 추후 검토·구현할 개선 과제와 설계 시 확인해야 할 포인트를 기록해 두는 문서입니다.

---

## 현재 상태 요약 (`v1.0.1`)

- **BLE 입력 (키보드 → ESP32-S3)**: `hid_parser.c` + `key_state.c`가 6KRO 배열 리포트와 NKRO 비트맵 리포트를 **모두 수신·병합**합니다. (키보드를 NKRO 모드로 써도 입력 가능)
- **USB 출력 (ESP32-S3 → PC)**: `usb_hid.c` Interface 0에서 **표준 8바이트 Boot Keyboard 리포트(6KRO)**로 전송합니다. (일반 키 최대 6개 + Modifier 8키 별도)
- **멀티 소스 병합(`key_state.c`) 유지 이유**: 과거 CH9329 제약 때문만은 아니며, 단일 키보드가 6KRO/NKRO 리포트를 동시에 선언해 번갈아 보내는 경우의 상태 보존과, 추후 다중 키보드 동시 연결 시 수식키(Shift 등)·일반 키 병합을 위해 ESP32-S3 환경에서도 계속 유효한 기반 구조입니다. (레거시 제약은 **출력 슬롯을 6개로 제한하는 부분**뿐입니다.)

---

## 1. USB HID 풀 NKRO 출력 지원 (신중 검토 필요)

### 목표
- PC(OS) 환경에서는 6키 제한 없이 **풀 NKRO 동시 입력**을 지원하되,
- **BIOS / UEFI / KVM 스위치** 환경의 Boot Protocol 호환성을 해치지 않고,
- **USB 호스트 상태(Boot vs Report Protocol)**와 **BLE 키보드 측 입력 모드(6KRO vs NKRO)** 조합에 따라 자연스럽게 동작·전환되도록 설계.

### 고려 및 조사할 아키텍처 후보

1. **방안 A — 단일 키보드 인터페이스 + USB `SET_PROTOCOL` 자동 전환**
   - BIOS/UEFI가 `SET_PROTOCOL(HID_PROTOCOL_BOOT)`를 요청하면 8바이트 6KRO Boot 리포트 전송, OS(`HID_PROTOCOL_REPORT`)에서는 NKRO 비트맵 리포트 전송.
   - **검토/주의 포인트**:
     - TinyUSB에서 Boot Protocol(Report ID 없음, 8바이트)과 Report Protocol(NKRO 비트맵)을 단일 인터페이스에 공존시킬 때 Report ID 유무 처리 및 OS별(Windows / macOS / Linux / BIOS / KVM) 호환성.
     - 일부 KVM 스위치나 오래된 BIOS는 `SET_PROTOCOL`을 아예 보내지 않거나 비표준 순서로 동작하는 사례 확인 필요.

2. **방안 B — 듀얼 키보드 HID 인터페이스 분리 (QMK/ZMK 실전 패턴 참고)**
   - **Interface 0**: 순수 6KRO Boot Keyboard 유지 (BIOS/UEFI/KVM 100% 안전 보장).
   - **별도 Interface (또는 Shared Endpoint + Report ID)**: OS용 풀 NKRO 비트맵 키보드 리포트 제공.
   - **검토/주의 포인트**:
     - BLE 키보드가 6KRO 모드일 때 vs NKRO 모드일 때(또는 6키 이하 vs 7키 이상 입력 시) 어느 인터페이스로 라우팅할지 정책 결정.
     - 서로 다른 인터페이스 간 Modifier(Shift/Ctrl 등) 공유 여부 — Windows/macOS/Linux에서 Interface A의 Shift와 Interface B의 일반 키가 정상 조합되는지, 키보드 전환 시 눌려 있던 키가 꼬이지 않도록 release 처리 방법 검증 필요.

3. **외부 레퍼런스 조사 항목**
   - [ ] QMK Firmware의 `NKRO_ENABLE` + `SHARED_EP` / `hid_protocol` 구현 방식 조사
   - [ ] ZMK Firmware의 USB HID 6KRO/NKRO 및 Boot Protocol 구현 방식 조사
   - [ ] TinyUSB(`esp_tinyusb`)에서 `tud_hid_set_protocol_cb()` 및 다중 키보드 인터페이스 구성 사례 확인
   - [ ] macOS / Windows / Linux / BIOS / KVM 스위치별 NKRO 디스크립터 호환성 이슈 사례 수집

### 내부 구조 변경 예상 범위 (결정 후 반영)
- `key_state.c/h`: 다중 소스 병합 상태는 유지하되, 출력 빌더를 6KRO Boot 리포트용과 NKRO 비트맵 리포트용으로 분리(또는 둘 다 생성 가능하게 확장).
- `usb_hid.c/h`: 선택한 USB HID 디스크립터 구조 및 호스트 프로토콜 상태(`tud_hid_set_protocol_cb`) 반영.

---

## 2. 다중 BLE 기기 연결 및 마우스/트랙포인트 지원 (보류 / 추후 검토)

- **배경**: 키보드 + 마우스(또는 트랙포인트) 동시 사용, 혹은 다중 키보드 자동 재연결 지원.
- **검토 포인트**:
  - [ ] ESP32-S3 NimBLE 동시 연결 수 한계 및 RAM/CPU 여유분 확인 (보통 3대 수준 기준, `CONFIG_BT_NIMBLE_MAX_CONNECTIONS`).
  - [ ] 최근 페어링한 N대 기기를 FIFO/LRU 구조로 NVS에 저장·관리하는 정책과 페어링 UX(버튼 동작 / LED 표시).
  - [ ] `hid_parser.c`에 마우스(Generic Desktop Mouse — X/Y, Wheel, Buttons) 리포트 파싱 추가.
  - [ ] `usb_hid.c`에 Boot Mouse 또는 Relative Mouse HID 인터페이스 추가 (BIOS/KVM 호환성 영향 확인).
  - [ ] 다중 키보드 연결 시 기존 `key_state.c` 다중 소스 병합 구조 그대로 활용.

---

## 3. 롱텀 테스트 관찰 항목 (진행 중)

- [ ] PC 퇴근/절전/장시간 상시 전원 유지 후, 꺼져 있던 BLE 키보드를 다시 켰을 때 자동 재연결 안정성 확인
- [ ] 키보드를 다른 기기(멀티페어링 타 채널)에 장시간 연결해 썼다가 다시 변환기 채널로 돌아왔을 때 재연결 복구 여부 확인
- [ ] 장시간 사용 시 메모리 누수, 예기치 않은 재부팅, 입력 지연 누적 여부 확인 (`diag.c` UART0 로그 포함)

---

## 4. 문서 및 기타 정리

- [ ] `README.md` / `README.ko.md`의 `6KRO/NKRO 병합` 표현을 "BLE 6KRO/NKRO 입력 수신·병합 → USB 6KRO 표준 부트 리포트 출력"으로 양쪽 언어 동일하게 명확화
- [ ] 사용자 매뉴얼(`docs/USER_MANUAL.ko.md`)의 HTML/PDF 변환 및 릴리즈 첨부 여부 추후 검토
