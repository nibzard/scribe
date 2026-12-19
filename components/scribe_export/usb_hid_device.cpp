#include "usb_hid_device.h"
#include "sdkconfig.h"
#include <atomic>
#include <esp_log.h>

#if defined(CONFIG_TINYUSB_HID_COUNT) && (CONFIG_TINYUSB_HID_COUNT > 0)
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "class/hid/hid_device.h"
#include <tusb.h>

static const char* TAG = "SCRIBE_USB_HID";

// The UI task and the storage task (USB drive mode) call the functions of this file
static std::atomic<bool> s_initialized{false};

#define TUSB_DESC_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)

static const char kLangId[] = {0x09, 0x04};

static const uint8_t kHidReportDescriptor[] = {
    TUD_HID_REPORT_DESC_KEYBOARD()
};

static const tusb_desc_device_t kHidDeviceDescriptor = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
#if CONFIG_TINYUSB_DESC_USE_ESPRESSIF_VID
    .idVendor = TINYUSB_ESPRESSIF_VID,
#else
    .idVendor = CONFIG_TINYUSB_DESC_CUSTOM_VID,
#endif
    .idProduct = 0x4004,
    .bcdDevice = CONFIG_TINYUSB_DESC_BCD_DEVICE,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};

static const char* kHidStringDescriptor[] = {
    kLangId,  // 0: English (0x0409)
    CONFIG_TINYUSB_DESC_MANUFACTURER_STRING,
    CONFIG_TINYUSB_DESC_PRODUCT_STRING,
    CONFIG_TINYUSB_DESC_SERIAL_STRING,
    "Scribe HID Keyboard",
};

// The last value of the HID descriptor is the polling interval of the endpoint. Full-speed: the
// interval in milliseconds. High-speed: the exponent of 125 microseconds, thus 4 gives 1 ms.
// A high-speed interval of 10 gives 64 ms. The computer then takes at most 15 key reports in
// one second.
static const uint8_t kHidConfigFullSpeed[] = {
    // Configuration number, interface count, string index, total length, attributes, power in mA
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUSB_DESC_TOTAL_LEN, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    // Interface number, string index, boot protocol, report descriptor len, EP In address, size & polling interval
    TUD_HID_DESCRIPTOR(0, 4, true, sizeof(kHidReportDescriptor), 0x81, 16, 8),
};

#if TUD_OPT_HIGH_SPEED
static const uint8_t kHidConfigHighSpeed[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUSB_DESC_TOTAL_LEN, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(0, 4, true, sizeof(kHidReportDescriptor), 0x81, 16, 4),
};
#endif

extern "C" {

uint8_t const* tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return kHidReportDescriptor;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                               uint8_t* buffer, uint16_t reqlen) {
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                           uint8_t const* buffer, uint16_t bufsize) {
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)bufsize;
}

} // extern "C"

esp_err_t initUsbHidDevice() {
    if (s_initialized) {
        return ESP_OK;
    }

    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
    tusb_cfg.descriptor.device = &kHidDeviceDescriptor;
    tusb_cfg.descriptor.full_speed_config = kHidConfigFullSpeed;
    tusb_cfg.descriptor.string = kHidStringDescriptor;
    tusb_cfg.descriptor.string_count = sizeof(kHidStringDescriptor) / sizeof(kHidStringDescriptor[0]);
#if TUD_OPT_HIGH_SPEED
    tusb_cfg.descriptor.high_speed_config = kHidConfigHighSpeed;
#endif

    esp_err_t ret = tinyusb_driver_install(&tusb_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "TinyUSB driver install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_initialized = true;
    return ESP_OK;
}

esp_err_t deinitUsbHidDevice() {
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret = tinyusb_driver_uninstall();
    if (ret == ESP_OK || ret == ESP_ERR_NOT_SUPPORTED) {
        s_initialized = false;
        return ESP_OK;
    }
    return ret;
}

bool usbHidDeviceIsInstalled() {
    return s_initialized.load();
}

esp_err_t usbHidSendReport(uint8_t modifier, const uint8_t keycode[6]) {
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // Build HID report: modifier, reserved, 6 keycodes
    uint8_t report[8] = {modifier, 0};
    if (keycode) {
        for (int i = 0; i < 6; i++) {
            report[2 + i] = keycode[i] ? keycode[i] : 0;
        }
    }

    // Send report (tinyusb task runs automatically)
    if (!tud_hid_ready()) {
        return ESP_ERR_INVALID_STATE;
    }

    tud_hid_report(0, report, sizeof(report));
    return ESP_OK;
}

#else
esp_err_t initUsbHidDevice() {
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t deinitUsbHidDevice() {
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t usbHidSendReport(uint8_t modifier, const uint8_t keycode[6]) {
    return ESP_ERR_NOT_SUPPORTED;
}

bool usbHidDeviceIsInstalled() {
    return false;
}
#endif
