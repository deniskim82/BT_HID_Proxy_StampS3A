/**
 * @file usb_hid.c
 * @brief Native ESP32-S3 USB HID device driver implementation (TinyUSB)
 *
 * Single-writer design matching the original CH9329 driver: every outgoing
 * report is queued to one TX task so BLE callbacks never block waiting for
 * USB IN endpoints to become ready.
 */

#include "usb_hid.h"
#include "config.h"
#include "diag.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "tinyusb.h"
#include "class/hid/hid_device.h"

static const char *TAG = "USB_HID";

/* ============================================================================
 * USB HID Descriptors
 * ============================================================================ */

enum {
    ITF_NUM_HID_KB = 0,
    ITF_NUM_HID_EXT,
    ITF_NUM_TOTAL
};

#define EPNUM_HID_KB_IN         0x81
#define EPNUM_HID_EXT_IN        0x82

#define EXT_REPORT_ID_CONSUMER  1
#define EXT_REPORT_ID_SYSTEM    2

// Interface 0: Standard Boot Keyboard (no Report ID for full BIOS/UEFI/KVM
// Boot Protocol compatibility). Carries 8-byte keyboard input + 5-bit LED output.
static const uint8_t s_kb_report_desc[] = {
    TUD_HID_REPORT_DESC_KEYBOARD()
};

// Interface 1: Consumer Control (16-bit usage code) + System Control (Power/Sleep/Wake)
static const uint8_t s_ext_report_desc[] = {
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(EXT_REPORT_ID_CONSUMER)),
    TUD_HID_REPORT_DESC_SYSTEM_CONTROL(HID_REPORT_ID(EXT_REPORT_ID_SYSTEM)),
};

// Class defined at interface level (0x00) so the host treats this strictly as
// a standard driverless USB HID keyboard with no extra CDC/composite class overhead.
static const tusb_desc_device_t s_device_desc = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = 0x00,
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = 0x303A,   // Espressif Systems
    .idProduct          = 0x4004,   // BT HID Proxy (ESP32-S3)
    .bcdDevice          = 0x0100,
    .iManufacturer      = 0x01,
    .iProduct           = 0x02,
    .iSerialNumber      = 0x03,
    .bNumConfigurations = 0x01,
};

#define TUSB_DESC_TOTAL_LEN  (TUD_CONFIG_DESC_LEN + ITF_NUM_TOTAL * TUD_HID_DESC_LEN)

static const uint8_t s_config_desc[] = {
    // Configuration 1, 2 interfaces, string 0, total length, remote wakeup, 100 mA
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, TUSB_DESC_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),

    // Interface 0: Boot Keyboard, 8-byte IN EP, 4 ms polling interval (250 Hz)
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_KB, 4, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(s_kb_report_desc), EPNUM_HID_KB_IN, 8, 4),

    // Interface 1: Consumer + System Control, 8-byte IN EP, 10 ms polling interval
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_EXT, 5, HID_ITF_PROTOCOL_NONE,
                       sizeof(s_ext_report_desc), EPNUM_HID_EXT_IN, 8, 10),
};

static char s_serial_str[16] = "STAMPS3A";

static const char *s_string_desc[] = {
    (const char[]){0x09, 0x04}, // 0: English (0x0409)
    "BT_HID_Proxy",             // 1: Manufacturer
    "BT HID Proxy Keyboard",    // 2: Product
    s_serial_str,               // 3: Serial (populated from chip MAC)
    "HID Keyboard",             // 4: Interface 0
    "HID Consumer Control",     // 5: Interface 1
};

/* ============================================================================
 * Private Types & State
 * ============================================================================ */

typedef enum {
    TX_MSG_KB_REPORT = 0,   // 8-byte boot keyboard report
    TX_MSG_RELEASE_ALL,     // Force-send empty keyboard report, reset dedup
    TX_MSG_CONSUMER,        // 16-bit consumer usage code (0 = released)
    TX_MSG_SYSTEM,          // System control code (0=none, 1=Power, 2=Sleep, 3=Wake)
} tx_msg_type_t;

typedef struct {
    tx_msg_type_t type;
    union {
        uint8_t kb[8];
        uint16_t consumer;
        uint8_t system;
    };
} tx_msg_t;

static bool s_initialized = false;
static QueueHandle_t s_tx_queue = NULL;
static TaskHandle_t s_tx_task_handle = NULL;
static SemaphoreHandle_t s_ep_done_sem[ITF_NUM_TOTAL] = {NULL, NULL};
static volatile bool s_tasks_running = false;

static usb_hid_led_cb_t s_led_callback = NULL;
static volatile uint8_t s_host_led_status = 0;
static volatile bool s_host_led_valid = false;

// Cached last keyboard report for GET_REPORT responses
static uint8_t s_last_kb_report[8] = {0};

// Track USB mount/suspend state changes for diagnostics
static int s_last_mounted = -1;
static int s_last_suspended = -1;

/* ============================================================================
 * TinyUSB HID Callbacks
 * ============================================================================ */

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    if (instance == ITF_NUM_HID_KB) {
        return s_kb_report_desc;
    }
    return s_ext_report_desc;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen)
{
    (void)report_id;
    if (instance == ITF_NUM_HID_KB &&
        report_type == HID_REPORT_TYPE_INPUT &&
        buffer != NULL && reqlen >= sizeof(s_last_kb_report)) {
        memcpy(buffer, s_last_kb_report, sizeof(s_last_kb_report));
        return sizeof(s_last_kb_report);
    }
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    (void)report_id;
    if (instance != ITF_NUM_HID_KB || buffer == NULL || bufsize < 1) {
        return;
    }
    if (report_type != HID_REPORT_TYPE_OUTPUT && report_type != 0) {
        return;
    }

    uint8_t led = buffer[0] & 0x1F;
    bool changed = (!s_host_led_valid || led != s_host_led_status);
    s_host_led_status = led;
    s_host_led_valid = true;

    if (changed) {
        ESP_LOGD(TAG, "Host LED status: 0x%02X (Num=%d Caps=%d Scroll=%d)",
                 led, (led & 0x01) != 0, (led & 0x02) != 0, (led & 0x04) != 0);
        if (s_led_callback != NULL) {
            s_led_callback(led);
        }
    }
}

void tud_hid_report_complete_cb(uint8_t instance, uint8_t const *report,
                                uint16_t len)
{
    (void)report;
    (void)len;
    if (instance < ITF_NUM_TOTAL && s_ep_done_sem[instance] != NULL) {
        xSemaphoreGive(s_ep_done_sem[instance]);
    }
}

/* ============================================================================
 * USB State Diagnostics
 * ============================================================================ */

void usb_hid_check_state(void)
{
    if (!s_initialized) {
        return;
    }

    int mounted = tud_mounted() ? 1 : 0;
    if (mounted != s_last_mounted) {
        s_last_mounted = mounted;
        diag_event("USB %s", mounted ? "MOUNTED" : "UNMOUNTED");
    }

    int suspended = tud_suspended() ? 1 : 0;
    if (suspended != s_last_suspended) {
        s_last_suspended = suspended;
        if (mounted || suspended) {
            diag_event("USB %s", suspended ? "SUSPENDED" : "RESUMED");
        }
    }
}

/* ============================================================================
 * TX Task
 * ============================================================================ */

static bool wait_ep_ready(uint8_t instance, uint32_t timeout_ms)
{
    if (!tud_mounted()) {
        return false;
    }
    if (tud_hid_n_ready(instance)) {
        return true;
    }

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    while (tud_mounted() && !tud_hid_n_ready(instance)) {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(deadline - now) <= 0) {
            return false;
        }
        TickType_t remain = deadline - now;
        TickType_t wait_ticks = (remain < pdMS_TO_TICKS(5)) ? remain : pdMS_TO_TICKS(5);
        if (s_ep_done_sem[instance] != NULL) {
            xSemaphoreTake(s_ep_done_sem[instance], wait_ticks);
        } else {
            vTaskDelay(1);
        }
    }
    return tud_mounted() && tud_hid_n_ready(instance);
}

static bool wake_host_if_needed(bool has_activity)
{
    if (!tud_suspended()) {
        return true;
    }
    if (!has_activity) {
        return false;
    }
    ESP_LOGI(TAG, "USB suspended - signaling remote wakeup");
    tud_remote_wakeup();
    // Wait briefly for host to resume the bus before sending the report
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(100);
    while (tud_suspended() && (int32_t)(deadline - xTaskGetTickCount()) > 0) {
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return !tud_suspended();
}

static bool report_has_activity(const uint8_t kb[8])
{
    for (int i = 0; i < 8; i++) {
        if (kb[i] != 0) {
            return true;
        }
    }
    return false;
}

static void tx_task(void *pvParameters)
{
    (void)pvParameters;
    tx_msg_t msg;

    uint8_t last_kb[8] = {0};
    bool last_kb_valid = false;
    uint16_t last_consumer = 0;
    uint8_t last_system = 0;
    bool was_mounted = false;

    static const uint8_t empty_kb[8] = {0};

    // Diagnostics: confirm the first few reports actually go out on USB
    int log_budget = 10;

    while (s_tasks_running) {
        bool received = (xQueueReceive(s_tx_queue, &msg, pdMS_TO_TICKS(500)) == pdTRUE);

        usb_hid_check_state();

        bool mounted = tud_mounted();
        if (mounted != was_mounted) {
            was_mounted = mounted;
            // Reset dedup state whenever USB enumerates or disconnects so the
            // next key event after remount is always transmitted.
            last_kb_valid = false;
            last_consumer = 0;
            last_system = 0;
        }

        if (!received) {
            continue;
        }

        if (!mounted) {
            continue;
        }

        switch (msg.type) {
        case TX_MSG_KB_REPORT: {
            if (last_kb_valid && memcmp(msg.kb, last_kb, 8) == 0) {
                break;
            }
            if (!wake_host_if_needed(report_has_activity(msg.kb))) {
                break;
            }
            if (!wait_ep_ready(ITF_NUM_HID_KB, 50)) {
                ESP_LOGW(TAG, "USB KB endpoint busy, dropping report");
                g_diag.tx_drops++;
                break;
            }
            // Boot keyboard interface has no Report ID (report_id = 0)
            uint8_t keycodes[6];
            memcpy(keycodes, &msg.kb[2], 6);
            bool ok = tud_hid_n_keyboard_report(ITF_NUM_HID_KB, 0, msg.kb[0], keycodes);
            if (!ok) {
                ESP_LOGW(TAG, "tud_hid_n_keyboard_report failed");
                g_diag.tx_drops++;
                break;
            }
            memcpy(s_last_kb_report, msg.kb, 8);
            memcpy(last_kb, msg.kb, 8);
            last_kb_valid = true;

            if (log_budget > 0) {
                log_budget--;
                ESP_LOGI(TAG, "TX KB: %02X %02X %02X %02X %02X %02X %02X %02X",
                         msg.kb[0], msg.kb[1], msg.kb[2], msg.kb[3],
                         msg.kb[4], msg.kb[5], msg.kb[6], msg.kb[7]);
            }
            break;
        }

        case TX_MSG_RELEASE_ALL: {
            if (tud_suspended()) {
                memcpy(s_last_kb_report, empty_kb, 8);
                memcpy(last_kb, empty_kb, 8);
                last_kb_valid = true;
                break;
            }
            if (!wait_ep_ready(ITF_NUM_HID_KB, 50)) {
                g_diag.tx_drops++;
                break;
            }
            if (tud_hid_n_keyboard_report(ITF_NUM_HID_KB, 0, 0, NULL)) {
                memcpy(s_last_kb_report, empty_kb, 8);
                memcpy(last_kb, empty_kb, 8);
                last_kb_valid = true;
            } else {
                g_diag.tx_drops++;
            }
            break;
        }

        case TX_MSG_CONSUMER: {
            if (msg.consumer == last_consumer) {
                break;
            }
            if (!wake_host_if_needed(msg.consumer != 0)) {
                break;
            }
            if (!wait_ep_ready(ITF_NUM_HID_EXT, 50)) {
                ESP_LOGW(TAG, "USB EXT endpoint busy, dropping consumer 0x%04X",
                         msg.consumer);
                g_diag.tx_drops++;
                break;
            }
            uint16_t usage = msg.consumer;
            if (tud_hid_n_report(ITF_NUM_HID_EXT, EXT_REPORT_ID_CONSUMER,
                                 &usage, sizeof(usage))) {
                last_consumer = usage;
                ESP_LOGI(TAG, "TX CONSUMER: 0x%04X", usage);
            } else {
                g_diag.tx_drops++;
            }
            break;
        }

        case TX_MSG_SYSTEM: {
            if (msg.system == last_system) {
                break;
            }
            if (!wake_host_if_needed(msg.system != 0)) {
                break;
            }
            if (!wait_ep_ready(ITF_NUM_HID_EXT, 50)) {
                ESP_LOGW(TAG, "USB EXT endpoint busy, dropping system 0x%02X",
                         msg.system);
                g_diag.tx_drops++;
                break;
            }
            uint8_t code = msg.system;
            if (tud_hid_n_report(ITF_NUM_HID_EXT, EXT_REPORT_ID_SYSTEM,
                                 &code, sizeof(code))) {
                last_system = code;
                ESP_LOGI(TAG, "TX SYSTEM: 0x%02X", code);
            } else {
                g_diag.tx_drops++;
            }
            break;
        }
        }
    }

    s_tx_task_handle = NULL;
    vTaskDelete(NULL);
}

/* ============================================================================
 * Queue Helper
 * ============================================================================ */

static esp_err_t enqueue_msg(const tx_msg_t *msg)
{
    if (!s_initialized || s_tx_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xQueueSend(s_tx_queue, msg, pdMS_TO_TICKS(20)) != pdTRUE) {
        ESP_LOGW(TAG, "TX queue full, dropping msg type %d", msg->type);
        g_diag.tx_drops++;
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

/* ============================================================================
 * Public API
 * ============================================================================ */

esp_err_t usb_hid_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    // Build a deterministic per-board USB serial string from the eFuse MAC
    uint8_t mac[6] = {0};
    if (esp_efuse_mac_get_default(mac) == ESP_OK) {
        snprintf(s_serial_str, sizeof(s_serial_str),
                 "%02X%02X%02X%02X%02X%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }

    for (int i = 0; i < ITF_NUM_TOTAL; i++) {
        s_ep_done_sem[i] = xSemaphoreCreateBinary();
        if (s_ep_done_sem[i] == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    const tinyusb_config_t tusb_cfg = {
        .device_descriptor = &s_device_desc,
        .string_descriptor = s_string_desc,
        .string_descriptor_count = sizeof(s_string_desc) / sizeof(s_string_desc[0]),
        .external_phy = false,
        .configuration_descriptor = s_config_desc,
    };

    esp_err_t ret = tinyusb_driver_install(&tusb_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb_driver_install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_tx_queue = xQueueCreate(USB_HID_TX_QUEUE_LEN, sizeof(tx_msg_t));
    if (s_tx_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_tasks_running = true;
    if (xTaskCreate(tx_task, "usb_hid_tx", 3072, NULL, 10, &s_tx_task_handle) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create USB HID TX task");
        s_tasks_running = false;
        vQueueDelete(s_tx_queue);
        s_tx_queue = NULL;
        return ESP_FAIL;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "Native USB HID initialized (serial=%s, 2 HID interfaces)",
             s_serial_str);
    return ESP_OK;
}

void usb_hid_deinit(void)
{
    if (!s_initialized) {
        return;
    }

    usb_hid_release_all_keys();

    s_tasks_running = false;
    int timeout = 20;
    while (s_tx_task_handle != NULL && timeout-- > 0) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (s_tx_queue != NULL) {
        vQueueDelete(s_tx_queue);
        s_tx_queue = NULL;
    }
    for (int i = 0; i < ITF_NUM_TOTAL; i++) {
        if (s_ep_done_sem[i] != NULL) {
            vSemaphoreDelete(s_ep_done_sem[i]);
            s_ep_done_sem[i] = NULL;
        }
    }

    s_initialized = false;
    ESP_LOGI(TAG, "De-initialized");
}

esp_err_t usb_hid_send_keyboard_report(const uint8_t data[8])
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    tx_msg_t msg = { .type = TX_MSG_KB_REPORT };
    memcpy(msg.kb, data, 8);
    return enqueue_msg(&msg);
}

esp_err_t usb_hid_release_all_keys(void)
{
    tx_msg_t msg = { .type = TX_MSG_RELEASE_ALL };
    return enqueue_msg(&msg);
}

esp_err_t usb_hid_send_consumer_usages(const uint16_t *usages, int count)
{
#if !USB_HID_ENABLE_MEDIA_KEYS
    (void)usages;
    (void)count;
    return ESP_OK;
#else
    tx_msg_t msg = { .type = TX_MSG_CONSUMER, .consumer = 0 };

    if (usages != NULL && count > 0) {
        // Descriptor carries one 16-bit consumer usage (0x0000..0x03FF)
        for (int i = 0; i < count; i++) {
            if (usages[i] != 0 && usages[i] <= 0x03FF) {
                msg.consumer = usages[i];
                break;
            }
        }
    }

    return enqueue_msg(&msg);
#endif
}

esp_err_t usb_hid_send_system_usages(const uint16_t *usages, int count)
{
#if !USB_HID_ENABLE_MEDIA_KEYS
    (void)usages;
    (void)count;
    return ESP_OK;
#else
    tx_msg_t msg = { .type = TX_MSG_SYSTEM, .system = 0 };

    if (usages != NULL && count > 0) {
        for (int i = 0; i < count; i++) {
            switch (usages[i]) {
            case 0x0081: msg.system = 0x01; break;  // System Power Down
            case 0x0082: msg.system = 0x02; break;  // System Sleep
            case 0x0083: msg.system = 0x03; break;  // System Wake Up
            default:
                ESP_LOGD(TAG, "System usage 0x%04X not supported", usages[i]);
                break;
            }
            if (msg.system != 0) {
                break;
            }
        }
    }

    return enqueue_msg(&msg);
#endif
}

void usb_hid_set_led_callback(usb_hid_led_cb_t cb)
{
    s_led_callback = cb;
}

uint8_t usb_hid_get_led_status(void)
{
    return s_host_led_status;
}

bool usb_hid_has_led_status(void)
{
    return s_host_led_valid;
}

bool usb_hid_is_mounted(void)
{
    return s_initialized && tud_mounted();
}

bool usb_hid_is_suspended(void)
{
    return s_initialized && tud_suspended();
}

bool usb_hid_is_ready(void)
{
    return s_initialized;
}
