// ABOUTME: USB HID host keyboard transport. The reports of the USB keyboard go to a KeyPipeline.
// ABOUTME: The keyboard task polls the repeat of the pipeline and sends the events to the callback.
#include "keyboard_host.h"
#include <esp_log.h>
#include <esp_timer.h>
#include <mutex>

static const char* TAG = "SCRIBE_KBD_HOST";

static constexpr uint32_t kRepeatPollMs = 10;
// The time that `stop` and `start` wait for the task of the USB host library to leave.
static constexpr uint32_t kLibTaskWaitMs = 1000;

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

    initialized_.store(true);
    ESP_LOGI(TAG, "USB HID host initialized");
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::start() {
#if !SCRIBE_HAS_USB_HID
    ESP_LOGW(TAG, "Keyboard host not supported");
    return ESP_ERR_NOT_SUPPORTED;
#else
    // Without the USB host library, a task of the host has nothing to do. The task of the
    // library would ask the library for events without a stop.
    if (!initialized_.load()) {
        ESP_LOGW(TAG, "Keyboard host is not initialized");
        return ESP_ERR_INVALID_STATE;
    }
    if (running_.load()) return ESP_OK;

    // The task of the keyboard comes first: it is there before the library gives events.
    if (!keyboard_task_exists_.exchange(true)) {
        BaseType_t ret = xTaskCreate(keyboardHostTask, "kbd_host", 4096, this, 5, nullptr);
        if (ret != pdPASS) {
            keyboard_task_exists_.store(false);
            ESP_LOGE(TAG, "Failed to create keyboard host task");
            return ESP_ERR_NO_MEM;
        }
    }

    esp_err_t ret = startLibTask();
    if (ret != ESP_OK) {
        return ret;
    }

    running_.store(true);
    ESP_LOGI(TAG, "Keyboard host started");
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::stop() {
#if !SCRIBE_HAS_USB_HID
    return ESP_ERR_NOT_SUPPORTED;
#else
    running_.store(false);

    // The keyboard closes, and each key that is down sends its release.
    closeKeyboardDevice();

    // The task of the library leaves. It comes back with the next `start`.
    esp_err_t ret = stopLibTask();
    if (ret != ESP_OK) {
        return ret;
    }

    ESP_LOGI(TAG, "Keyboard host stopped");
    return ESP_OK;
#endif
}

esp_err_t KeyboardHost::startLibTask() {
    for (;;) {
        const LibTaskState state = lib_task_state_.load();
        if (state == LibTaskState::Running) {
            return ESP_OK;
        }
        if (state == LibTaskState::Leaving) {
            // A `stop` asked the task to leave. Only one task of this kind can ask the
            // library for events, thus the new task waits.
            if (!waitLibTaskGone()) {
                ESP_LOGW(TAG, "The task of the USB library did not leave");
                return ESP_ERR_TIMEOUT;
            }
            continue;
        }
        LibTaskState expected = LibTaskState::Gone;
        if (!lib_task_state_.compare_exchange_strong(expected, LibTaskState::Running)) {
            continue;  // Another task changed the state: read it again.
        }
        BaseType_t ret = xTaskCreate(usbLibTask, "usb_lib", 3072, this, 4, nullptr);
        if (ret != pdPASS) {
            lib_task_state_.store(LibTaskState::Gone);
            ESP_LOGE(TAG, "Failed to create USB lib task");
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }
}

esp_err_t KeyboardHost::stopLibTask() {
    LibTaskState expected = LibTaskState::Running;
    if (lib_task_state_.compare_exchange_strong(expected, LibTaskState::Leaving)) {
        // The task waits for an event of the library. The unblock makes that call return.
        usb_host_lib_unblock();
    } else if (lib_task_state_.load() == LibTaskState::Gone) {
        return ESP_OK;
    }
    if (!waitLibTaskGone()) {
        ESP_LOGW(TAG, "The task of the USB library did not leave in %u ms",
                 static_cast<unsigned>(kLibTaskWaitMs));
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

bool KeyboardHost::waitLibTaskGone() {
    const TickType_t ticks = pdMS_TO_TICKS(kLibTaskWaitMs);
    for (TickType_t waited = 0; waited < ticks; ++waited) {
        if (lib_task_state_.load() == LibTaskState::Gone) {
            return true;
        }
        vTaskDelay(1);
    }
    return lib_task_state_.load() == LibTaskState::Gone;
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
    // The first call of the driver tells the user through the callback DISCONNECTED, and
    // that callback comes here again: the second call removes the interface.
    if (hid_device_handle_) {
        hid_host_device_close(hid_device_handle_);
    }
#endif
    {
        std::lock_guard<std::mutex> lock(pipeline_mutex_);
        // Emit key-up events for any held keys (e.g. Space-hold HUD) before resetting state.
        const uint8_t empty[8] = {};
        pipeline_.ingestReport(empty, sizeof(empty), esp_timer_get_time());
        // A new keyboard starts without held keys, without Caps Lock, and without a dead key.
        pipeline_.reset();
    }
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
                host->handleReport(report, report_len);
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

void KeyboardHost::handleReport(const uint8_t* report, size_t len) {
    // Between `stop` and the next `start`, a report of the keyboard gives no key.
    if (!running_.load()) {
        return;
    }
    std::lock_guard<std::mutex> lock(pipeline_mutex_);
    if (pipeline_.ingestReport(report, len, esp_timer_get_time())) {
        return;
    }
    if (!report_len_warned_) {
        ESP_LOGW(TAG, "Invalid HID report (length %u); ignoring", static_cast<unsigned>(len));
        report_len_warned_ = true;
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
    KeyboardHost* host = static_cast<KeyboardHost*>(arg);

    ESP_LOGI(TAG, "USB lib task running");

    while (host->lib_task_state_.load() == LibTaskState::Running) {
        // The function returns when a port event comes: a device that connects or
        // disconnects. Without an event, the task does not wake. It handles each event
        // that waits before it returns, thus the transfer that the close of the keyboard
        // flushed is complete when the task leaves.
        uint32_t event_flags = 0;
        if (usb_host_lib_handle_events(portMAX_DELAY, &event_flags) != ESP_OK) {
            // The library is not installed. The task must not run without a stop.
            vTaskDelay(1);
            continue;
        }
        if (event_flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            usb_host_device_free_all();
        }
        if (event_flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) {
            ESP_LOGI(TAG, "USB host: all devices freed");
        }
    }

    // `stop` unblocked the call above and waits for this state.
    host->lib_task_state_.store(LibTaskState::Gone);
    vTaskDelete(nullptr);
}

void KeyboardHost::keyboardHostTask(void* arg) {
    KeyboardHost* host = static_cast<KeyboardHost*>(arg);

    ESP_LOGI(TAG, "Keyboard host task running");

    // The loop has no end. The driver gives no way to wake a task that waits for events
    // without a time limit, thus a task that ends is a task that is gone for good.
    for (;;) {
        // Between `stop` and the next `start`, the task handles the events of the driver
        // only: it gives no repeat. `stop` closed the keyboard and reset the pipeline.
        TickType_t wait = portMAX_DELAY;
        {
            std::lock_guard<std::mutex> lock(host->pipeline_mutex_);
            if (host->running_.load()) {
                host->pipeline_.pollRepeat(esp_timer_get_time());
                // The function below returns when a report of the device arrives or when
                // the time is over. While the user holds a key, a repeat comes due, thus the
                // task looks again after kRepeatPollMs. Without a held key, no repeat is
                // due: the task waits for a report only.
                if (host->pipeline_.repeatActive()) {
                    wait = pdMS_TO_TICKS(kRepeatPollMs);
                }
            }
        }
        // A timeout is a normal result: no report came in the time of the wait. The next
        // pass polls the repeat again.
        const esp_err_t ret = hid_host_handle_events(wait);
        if (ret != ESP_OK && ret != ESP_ERR_TIMEOUT) {
            // An error is no reason to end the task: no task of the keyboard would come
            // back. The task waits one tick, so that it does not run without a stop.
            if (!host->events_error_warned_) {
                ESP_LOGW(TAG, "The HID driver gave an error: %s", esp_err_to_name(ret));
                host->events_error_warned_ = true;
            }
            vTaskDelay(1);
        } else {
            host->events_error_warned_ = false;
        }
    }
}
