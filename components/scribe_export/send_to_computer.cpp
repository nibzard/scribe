#include "send_to_computer.h"
#include "usb_hid_device.h"
#include "sdkconfig.h"
#include "../scribe_input/keyboard_host_control.h"
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#if defined(CONFIG_TINYUSB_HID_COUNT) && (CONFIG_TINYUSB_HID_COUNT > 0)
#define SCRIBE_TINYUSB_HID 1
#else
#define SCRIBE_TINYUSB_HID 0
#endif

#if SCRIBE_TINYUSB_HID
#include <tusb.h>
#endif

static const char* TAG = "SCRIBE_SEND";

namespace {

// The maximum number of characters in one second. A faster send overflows the keyboard buffer
// of some computers.
constexpr int kCharsPerSecond = 80;
// A key is down for this time: at least one tick of FreeRTOS
constexpr TickType_t kKeyHoldTicks =
    (pdMS_TO_TICKS(1000 / kCharsPerSecond / 2) > 0) ? pdMS_TO_TICKS(1000 / kCharsPerSecond / 2) : 1;
// The time for the computer to set up the device after the cable is connected
constexpr int64_t kHostWaitUs = 5 * 1000 * 1000;
// The time for one key report. A slow computer takes a report later than the polling interval.
constexpr int64_t kReportWaitUs = 1000 * 1000;
// The time for the last report, which releases the keys after a stopped or failed send
constexpr int64_t kReleaseWaitUs = 200 * 1000;
// The time between two progress calls
constexpr int64_t kProgressIntervalUs = 500 * 1000;
// The time for a stopped send to end, so that a new send can start
constexpr TickType_t kStopWaitTicks = pdMS_TO_TICKS(500);

constexpr uint8_t kHidInstance = 0;

} // namespace

SendToComputer& SendToComputer::getInstance() {
    static SendToComputer instance;
    return instance;
}

esp_err_t SendToComputer::switchToDeviceMode() {
#if !SCRIBE_TINYUSB_HID
    return ESP_ERR_NOT_SUPPORTED;
#else
    // The USB drive mode uninstalls the USB device stack. Install it again when necessary.
    if (!usbHidDeviceIsInstalled()) {
        esp_err_t ret = initUsbHidDevice();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "The USB device stack did not start: %s", esp_err_to_name(ret));
            return ret;
        }
    }

    // The keyboard host must not read the USB port while the device types on it.
    keyboard_was_running_.store(keyboard_host_is_running());
    if (keyboard_was_running_.load()) {
        keyboard_host_stop();
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    device_mode_active_.store(true);
    return ESP_OK;
#endif
}

void SendToComputer::switchToHostMode() {
    device_mode_active_.store(false);
    if (keyboard_was_running_.exchange(false)) {
        esp_err_t ret = keyboard_host_start();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "The keyboard host did not start again: %s", esp_err_to_name(ret));
        }
    }
}

esp_err_t SendToComputer::start(std::string text, SendCompleteCallback callback,
                                SendProgressCallback progress) {
#if !SCRIBE_TINYUSB_HID
    (void)text;
    (void)callback;
    (void)progress;
    ESP_LOGW(TAG, "The build has no USB HID device. Set CONFIG_TINYUSB_HID_COUNT > 0.");
    return ESP_ERR_NOT_SUPPORTED;
#else
    // A stopped send ends in a moment. Wait for it: two tasks must not type at the same time.
    TickType_t waited = 0;
    while (running_.load() && waited < kStopWaitTicks) {
        vTaskDelay(1);
        ++waited;
    }
    if (running_.load()) {
        ESP_LOGW(TAG, "A stopped send did not end yet");
        return ESP_ERR_INVALID_STATE;
    }

    Session* session = new (std::nothrow) Session();
    if (!session) {
        return ESP_ERR_NO_MEM;
    }
    session->id = ++session_counter_;
    session->text = std::move(text);
    session->layout = getKeyboardLayout();
    session->on_complete = std::move(callback);
    session->on_progress = std::move(progress);
    session->result.total = countSendCharacters(session->text);

    esp_err_t ret = switchToDeviceMode();
    if (ret != ESP_OK) {
        delete session;
        return ret;
    }

    current_session_.store(session->id);
    pending_session_ = session;
    running_.store(true);

    BaseType_t task_ret = xTaskCreate(sendTask, "send_task", 4096, this, 3, nullptr);
    if (task_ret != pdPASS) {
        ESP_LOGE(TAG, "The send task did not start");
        running_.store(false);
        pending_session_ = nullptr;
        delete session;
        switchToHostMode();
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Send %zu characters (session %lu)", session->result.total,
             static_cast<unsigned long>(session->id));
    return ESP_OK;
#endif
}

void SendToComputer::stop() {
    // The send task compares this number with its own number. The function must not wait: the
    // UI task calls it when the user touches **Stop**.
    stop_session_.store(current_session_.load());
}

void SendToComputer::sendTask(void* arg) {
    SendToComputer* self = static_cast<SendToComputer*>(arg);
    Session* session = self->pending_session_;
    self->pending_session_ = nullptr;
    if (!session) {
        self->running_.store(false);
        vTaskDelete(nullptr);
        return;
    }

    self->runSession(*session);

    // The callback gets the address of a local copy. The object `session` is deleted below.
    const SendResult result = session->result;
    SendCompleteCallback on_complete = std::move(session->on_complete);
    delete session;

    if (on_complete) {
        on_complete(result);
    }
    vTaskDelete(nullptr);
}

bool SendToComputer::postReport(uint8_t modifiers, uint8_t keycode) {
#if !SCRIBE_TINYUSB_HID
    (void)modifiers;
    (void)keycode;
    return false;
#else
    // A keyboard report: modifiers, one reserved byte, six keys
    uint8_t report[8] = {};
    report[0] = modifiers;
    report[2] = keycode;
    return tud_hid_n_report(kHidInstance, 0, report, sizeof(report));
#endif
}

// `allow_stop` is false for the last report after a stop: that report must release the keys.
SendToComputer::Step SendToComputer::waitForEndpoint(Session& session, int64_t timeout_us,
                                                     bool allow_stop) {
#if !SCRIBE_TINYUSB_HID
    (void)session;
    (void)timeout_us;
    (void)allow_stop;
    return Step::NoHost;
#else
    const int64_t start = esp_timer_get_time();
    for (;;) {
        if (allow_stop && stop_session_.load() == session.id) {
            return Step::Stopped;
        }
        if (tud_hid_n_ready(kHidInstance)) {
            session.host_seen = true;
            return Step::Ok;
        }

        // `tud_ready` is true after the computer set up the device.
        const bool host_ready = tud_ready();
        if (host_ready) {
            session.host_seen = true;
        }
        if (!host_ready && session.host_seen) {
            // The computer disconnected the device during the send
            return Step::NoHost;
        }
        if (esp_timer_get_time() - start >= timeout_us) {
            return host_ready ? Step::UsbError : Step::NoHost;
        }
        vTaskDelay(1);
    }
#endif
}

SendToComputer::Step SendToComputer::typeKey(Session& session, uint8_t keycode, uint8_t modifiers) {
    Step step = waitForEndpoint(session, kReportWaitUs);
    if (step != Step::Ok) {
        return step;
    }
    if (!postReport(modifiers, keycode)) {
        return Step::UsbError;
    }

    // Wait until the computer has the report of the pressed key. Then keep the key down for a
    // moment, so that the computer sees the key down in one report and up in the next report.
    // Two reports with the same key down make the computer type the key one time only.
    step = waitForEndpoint(session, kReportWaitUs);
    if (step != Step::Ok) {
        return step;
    }
    vTaskDelay(kKeyHoldTicks);

    step = waitForEndpoint(session, kReportWaitUs);
    if (step != Step::Ok) {
        return step;
    }
    if (!postReport(0, 0)) {
        return Step::UsbError;
    }
    return Step::Ok;
}

SendToComputer::Step SendToComputer::releaseKeys(Session& session) {
    // The stop request must not stop this report: a key can be down on the computer.
    Step step = waitForEndpoint(session, kReleaseWaitUs, false);
    if (step != Step::Ok) {
        return step;
    }
    return postReport(0, 0) ? Step::Ok : Step::UsbError;
}

SendError SendToComputer::errorOf(Step step) {
    switch (step) {
        case Step::Ok:
            return SendError::None;
        case Step::Stopped:
            return SendError::Stopped;
        case Step::NoHost:
            return SendError::NoHost;
        case Step::UsbError:
            return SendError::UsbError;
    }
    return SendError::UsbError;
}

// The three functions below are the sink of `sendText`.

SendError SendToComputer::typeKey(uint8_t keycode, uint8_t modifiers) {
    return errorOf(typeKey(*typing_session_, keycode, modifiers));
}

bool SendToComputer::stopped() const {
    return stop_session_.load() == typing_session_->id;
}

void SendToComputer::progress(size_t sent, size_t total) {
    const int64_t now = esp_timer_get_time();
    if (typing_session_->on_progress && now >= next_progress_us_) {
        next_progress_us_ = now + kProgressIntervalUs;
        typing_session_->on_progress(sent, total);
    }
}

void SendToComputer::runSession(Session& session) {
    SendResult& result = session.result;
    typing_session_ = &session;

    // The computer sets up the device after the cable is connected. The wait also ends when
    // the user stops the send.
    const Step first = waitForEndpoint(session, kHostWaitUs);
    next_progress_us_ = esp_timer_get_time() + kProgressIntervalUs;
    const SendError error =
        first == Step::Ok ? sendText(session.text, result, *this, session.layout) : errorOf(first);

    result.complete = (error == SendError::None);
    result.error = error;

    // A stopped or failed send can leave a key down. Release the keys when the computer still
    // takes reports. On a clean send, wait briefly so the final key-release report is polled
    // before switching the USB controller back to host mode.
    if (error != SendError::None) {
        releaseKeys(session);
    } else {
        waitForEndpoint(session, kReleaseWaitUs, false);
    }

    ESP_LOGI(TAG, "Send ended: %s, %zu of %zu characters, %zu without a key",
             result.complete ? "complete" : "not complete", result.sent, result.total,
             result.unsupported);

    typing_session_ = nullptr;
    switchToHostMode();
    running_.store(false);
}
