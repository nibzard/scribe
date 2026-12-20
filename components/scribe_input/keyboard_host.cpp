#include "keyboard_host.h"
#include "key_repeater.h"
#include <esp_log.h>
#include <esp_timer.h>
#include <cstring>

static const char* TAG = "SCRIBE_KBD_HOST";

// The keyboard task looks for a due repeat at this period while the user holds a key
static constexpr uint32_t kRepeatPollMs = 10;

// Copies a UTF-8 text of 4 bytes at most to a buffer of 5 bytes
static void copyText(char out[5], const char* text) {
    size_t n = 0;
    for (; text && text[n] != '\0' && n < 4; ++n) {
        out[n] = text[n];
    }
    out[n] = '\0';
}

KeyboardHost::KeyboardHost() {
    tracker_.setCallback([this](uint8_t usage, bool pressed, uint8_t modifiers) {
        handleKey(usage, pressed, modifiers);
    });
}

KeyboardHost& KeyboardHost::getInstance() {
    static KeyboardHost instance;
    return instance;
}

esp_err_t KeyboardHost::init() {
#if !SCRIBE_HAS_USB_HID
    ESP_LOGW(TAG, "USB HID host not available in this IDF build");
    return ESP_ERR_NOT_SUPPORTED;
#else
    ESP_LOGI(TAG, "Initializing USB HID host keyboard...");

    // Initialize USB host library
    usb_host_config_t host_config = {};
    host_config.intr_flags = ESP_INTR_FLAG_LEVEL1;

    esp_err_t ret = usb_host_install(&host_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to install USB host: %s", esp_err_to_name(ret));
        return ret;
    }

    hid_host_driver_config_t hid_cfg = {
        .create_background_task = false,
        .task_priority = 0,
        .stack_size = 0,
        .core_id = tskNO_AFFINITY,
        .callback = hidDriverCallback,
        .callback_arg = this,
    };
    ret = hid_host_install(&hid_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to install HID host: %s", esp_err_to_name(ret));
        usb_host_uninstall();
        return ret;
    }

    ESP_LOGI(TAG, "USB HID host initialized");
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::start() {
#if !SCRIBE_HAS_USB_HID
    ESP_LOGW(TAG, "Keyboard host not supported");
    return ESP_ERR_NOT_SUPPORTED;
#else
    if (running_.load()) return ESP_OK;
    running_.store(true);

    // The lib task comes first: without it, no device connects.
    BaseType_t ret = xTaskCreate(usbLibTask, "usb_lib", 3072, this, 4, nullptr);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create USB lib task");
        running_.store(false);
        return ESP_ERR_NO_MEM;
    }

    // Create keyboard host task
    ret = xTaskCreate(keyboardHostTask, "kbd_host", 4096, this, 5, nullptr);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create keyboard host task");
        running_.store(false);
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Keyboard host started");
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::stop() {
#if !SCRIBE_HAS_USB_HID
    return ESP_ERR_NOT_SUPPORTED;
#else
    running_.store(false);

    // Close device if open. The close wakes the keyboard task, which then sees that it
    // must stop. Without an open device, the task stops at its next report.
    closeKeyboardDevice();

    ESP_LOGI(TAG, "Keyboard host stopped");
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::openKeyboardDevice(hid_host_device_handle_t device_handle) {
#if !SCRIBE_HAS_USB_HID
    (void)device_handle;
    return ESP_ERR_NOT_SUPPORTED;
#else
    hid_host_dev_params_t dev_params = {};
    esp_err_t ret = hid_host_device_get_params(device_handle, &dev_params);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to get HID device params: %s", esp_err_to_name(ret));
        return ret;
    }

    if (dev_params.proto != HID_PROTOCOL_KEYBOARD) {
        ESP_LOGI(TAG, "Ignoring HID device (proto=%u, subclass=%u)",
                 dev_params.proto, dev_params.sub_class);
        return ESP_OK;
    }

    hid_host_dev_info_t dev_info = {};
    if (hid_host_get_device_info(device_handle, &dev_info) == ESP_OK) {
        ESP_LOGI(TAG, "HID device VID=0x%04x PID=0x%04x", dev_info.VID, dev_info.PID);
    }

    hid_host_device_config_t dev_config = {
        .callback = hidHostCallback,
        .callback_arg = this,
    };

    ret = hid_host_device_open(device_handle, &dev_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open HID device: %s", esp_err_to_name(ret));
        return ret;
    }

    hid_device_handle_ = device_handle;
    device_subclass_ = dev_params.sub_class;
    device_proto_ = dev_params.proto;
    report_len_warned_ = false;
    connected_.store(true);

    if (dev_params.sub_class == HID_SUBCLASS_BOOT_INTERFACE) {
        ret = hid_class_request_set_protocol(device_handle, HID_REPORT_PROTOCOL_BOOT);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to set boot protocol: %s", esp_err_to_name(ret));
        }
        ret = hid_class_request_set_idle(device_handle, 0, 0);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to set idle: %s", esp_err_to_name(ret));
        }
    }

    ret = hid_host_device_start(device_handle);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to start HID device: %s", esp_err_to_name(ret));
    }

    ESP_LOGI(TAG, "Keyboard device opened (addr=%u iface=%u subclass=%u proto=%u)",
             dev_params.addr, dev_params.iface_num, dev_params.sub_class, dev_params.proto);
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::closeKeyboardDevice() {
#if SCRIBE_HAS_USB_HID
    if (hid_device_handle_) {
        hid_host_device_close(hid_device_handle_);
    }
#endif
    // A new keyboard starts without held keys, without Caps Lock, and without a dead key.
    tracker_.reset();
    mapper_.reset();
    repeater_.reset();
    repeat_usage_ = 0;
    hid_device_handle_ = nullptr;
    device_subclass_ = 0;
    device_proto_ = 0;
    report_len_warned_ = false;
    connected_.store(false);
    return ESP_OK;
}

void KeyboardHost::hidHostCallback(hid_host_device_handle_t hid_device_handle,
                                   const hid_host_interface_event_t event,
                                   void* arg) {
#if !SCRIBE_HAS_USB_HID
    (void)hid_device_handle;
    (void)event;
    (void)arg;
#else
    KeyboardHost* host = static_cast<KeyboardHost*>(arg);

    switch (event) {
        case HID_HOST_INTERFACE_EVENT_INPUT_REPORT: {
            if (host->device_proto_ != HID_PROTOCOL_KEYBOARD) {
                break;
            }
            uint8_t report[64] = {0};
            size_t report_len = 0;
            esp_err_t ret = hid_host_device_get_raw_input_report_data(
                hid_device_handle, report, sizeof(report), &report_len);
            if (ret == ESP_OK && report_len > 0) {
                host->parseHIDReport(report, report_len);
            }
            break;
        }
        case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
            ESP_LOGI(TAG, "HID keyboard disconnected");
            host->closeKeyboardDevice();
            break;
        case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
            ESP_LOGW(TAG, "HID transfer error");
            break;
        default:
            break;
    }
#endif
}

void KeyboardHost::parseHIDReport(const uint8_t* report, size_t len) {
    if (!tracker_.process(report, len)) {
        if (!report_len_warned_) {
            ESP_LOGW(TAG, "Invalid HID report (length %u); ignoring", static_cast<unsigned>(len));
            report_len_warned_ = true;
        }
        return;
    }
    // A modifier that the user presses during a repeat changes the repeated character.
    if (repeater_.activeUsage() != 0) {
        repeat_modifiers_ = report[0];
    }
}

void KeyboardHost::handleKey(uint8_t usage, bool pressed, uint8_t modifiers) {
    if (pressed) {
        mapper_.onKeyPress(usage);
    }
    const KeyEvent event = mapper_.makeEvent(usage, pressed, modifiers);
    if (event.key == KeyEvent::Key::UNKNOWN) {
        // Modifier keys and unknown keys do not go to the UI.
        return;
    }

    repeater_.onKey(pressed, usage, keyAutoRepeats(event.key), esp_timer_get_time());
    if (pressed && repeater_.activeUsage() == usage) {
        repeat_usage_ = usage;
        repeat_press_modifiers_ = modifiers;
        repeat_modifiers_ = modifiers;
        copyText(repeat_text_, event.text);
    }

    if (callback_) {
        callback_(event);
    }
}

void KeyboardHost::emitAutoRepeat() {
    if (!repeater_.poll(esp_timer_get_time())) {
        return;
    }
    KeyEvent event = mapper_.makeRepeatEvent(repeat_usage_, repeat_modifiers_);
    if (repeat_modifiers_ == repeat_press_modifiers_) {
        // The modifiers did not change. The repeat types the same text as the press. Thus
        // a composed character (for example "\xC3\xA9") repeats correctly.
        copyText(event.text, repeat_text_);
    }
    if (callback_) {
        callback_(event);
    }
}

void KeyboardHost::hidDriverCallback(hid_host_device_handle_t hid_device_handle,
                                     const hid_host_driver_event_t event,
                                     void* arg) {
#if !SCRIBE_HAS_USB_HID
    (void)hid_device_handle;
    (void)event;
    (void)arg;
#else
    KeyboardHost* host = static_cast<KeyboardHost*>(arg);
    if (event == HID_HOST_DRIVER_EVENT_CONNECTED) {
        ESP_LOGI(TAG, "HID device connected");
        host->openKeyboardDevice(hid_device_handle);
    }
#endif
}

void KeyboardHost::usbLibTask(void* arg) {
    (void)arg;

    ESP_LOGI(TAG, "USB lib task running");

    while (true) {
        // The function returns when a port event comes: a device that connects or
        // disconnects. Without an event, the task does not wake.
        uint32_t event_flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &event_flags);
        if (event_flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            usb_host_device_free_all();
        }
        if (event_flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) {
            ESP_LOGI(TAG, "USB host: all devices freed");
        }
    }
}

void KeyboardHost::keyboardHostTask(void* arg) {
    KeyboardHost* host = static_cast<KeyboardHost*>(arg);

    ESP_LOGI(TAG, "Keyboard host task running");

    while (host->running_.load()) {
        host->emitAutoRepeat();

        // The function returns when a report of the device arrives or when the time is over.
        // While the user holds a key, a repeat comes due, so the task looks again after
        // kRepeatPollMs. Without a held key, no repeat is due: the task waits for a report
        // only.
        const TickType_t wait =
            host->repeater_.activeUsage() != 0 ? pdMS_TO_TICKS(kRepeatPollMs) : portMAX_DELAY;
        if (hid_host_handle_events(wait) != ESP_OK) {
            break;
        }
    }

    vTaskDelete(nullptr);
}
