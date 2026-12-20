#include "send_to_computer.h"
#include "usb_hid_device.h"
#include "sdkconfig.h"
#include "../scribe_input/keyboard_host_control.h"
#include "../scribe_utils/utf8.h"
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
constexpr uint8_t kLeftShift = 0x02;

// One USB HID usage with its modifiers
struct HidKey {
    uint8_t keycode = 0;     // 0 when the keyboard has no key
    uint8_t modifiers = 0;
};

// The key for an ASCII character on a USB keyboard (US layout)
HidKey asciiToHid(unsigned char c) {
    HidKey key;
    if (c >= 'a' && c <= 'z') {
        key.keycode = static_cast<uint8_t>(0x04 + (c - 'a'));
        return key;
    }
    if (c >= 'A' && c <= 'Z') {
        key.keycode = static_cast<uint8_t>(0x04 + (c - 'A'));
        key.modifiers = kLeftShift;
        return key;
    }
    if (c >= '1' && c <= '9') {
        key.keycode = static_cast<uint8_t>(0x1E + (c - '1'));
        return key;
    }

    struct Pair {
        char ch;
        uint8_t keycode;
        bool shift;
    };
    static const Pair kPairs[] = {
        {'0', 0x27, false}, {'\n', 0x28, false}, {'\t', 0x2B, false}, {' ', 0x2C, false},
        {'-', 0x2D, false}, {'_', 0x2D, true},   {'=', 0x2E, false}, {'+', 0x2E, true},
        {'[', 0x2F, false}, {'{', 0x2F, true},   {']', 0x30, false}, {'}', 0x30, true},
        {'\\', 0x31, false}, {'|', 0x31, true},  {';', 0x33, false}, {':', 0x33, true},
        {'\'', 0x34, false}, {'"', 0x34, true},  {'`', 0x35, false}, {'~', 0x35, true},
        {',', 0x36, false}, {'<', 0x36, true},   {'.', 0x37, false}, {'>', 0x37, true},
        {'/', 0x38, false}, {'?', 0x38, true},   {'!', 0x1E, true},  {'@', 0x1F, true},
        {'#', 0x20, true},  {'$', 0x21, true},   {'%', 0x22, true},  {'^', 0x23, true},
        {'&', 0x24, true},  {'*', 0x25, true},   {'(', 0x26, true},  {')', 0x27, true},
    };
    for (const Pair& pair : kPairs) {
        if (pair.ch == c) {
            key.keycode = pair.keycode;
            key.modifiers = pair.shift ? kLeftShift : 0;
            return key;
        }
    }
    return key;
}

// Characters that a document can have from other sources, with the ASCII text that the device
// types instead. The result has at most three characters. The return value is the length of the
// text, or 0 when there is no replacement.
size_t asciiForCodePoint(uint32_t cp, char out[4]) {
    switch (cp) {
        // Spaces that look like a normal space
        case 0x00A0:  // No-break space
        case 0x2007:  // Figure space
        case 0x202F:  // Narrow no-break space
            out[0] = ' ';
            return 1;
        // Quotation marks
        case 0x2018:
        case 0x2019:
        case 0x201B:
        case 0x2032:
            out[0] = '\'';
            return 1;
        case 0x201C:
        case 0x201D:
        case 0x201F:
        case 0x2033:
        case 0x00AB:  // Left-pointing double angle quotation mark
        case 0x00BB:  // Right-pointing double angle quotation mark
            out[0] = '"';
            return 1;
        // Dashes
        case 0x2010:
        case 0x2011:
        case 0x2012:
        case 0x2013:
        case 0x2014:
        case 0x2015:
        case 0x2212:  // Minus sign
            out[0] = '-';
            return 1;
        case 0x2026:  // Ellipsis
            out[0] = '.';
            out[1] = '.';
            out[2] = '.';
            return 3;
        case 0x2022:  // Bullet
            out[0] = '*';
            return 1;
        case 0x2039:  // Single left angle quotation mark
            out[0] = '<';
            return 1;
        case 0x203A:  // Single right angle quotation mark
            out[0] = '>';
            return 1;
        // Ligatures
        case 0x00C6:
            out[0] = 'A';
            out[1] = 'E';
            return 2;
        case 0x00E6:
            out[0] = 'a';
            out[1] = 'e';
            return 2;
        case 0x0152:
            out[0] = 'O';
            out[1] = 'E';
            return 2;
        case 0x0153:
            out[0] = 'o';
            out[1] = 'e';
            return 2;
        default:
            break;
    }
    return 0;
}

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
    session->on_complete = std::move(callback);
    session->on_progress = std::move(progress);
    session->result.total = utf8::countChars(session->text, 0, session->text.size());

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

void SendToComputer::runSession(Session& session) {
    SendResult& result = session.result;
    const std::string& text = session.text;

    // The computer sets up the device after the cable is connected. The wait also ends when
    // the user stops the send.
    Step step = waitForEndpoint(session, kHostWaitUs);
    int64_t next_progress_us = esp_timer_get_time() + kProgressIntervalUs;

    size_t pos = 0;
    while (step == Step::Ok && pos < text.size()) {
        if (stop_session_.load() == session.id) {
            step = Step::Stopped;
            break;
        }

        size_t length = 1;
        uint32_t cp = utf8::decodeAt(text, pos, &length);
        pos += length;

        // A Windows line break is one Enter. A line break alone is also one Enter.
        if (cp == '\r') {
            if (pos < text.size() && text[pos] == '\n') {
                ++result.sent;
                continue;  // The line feed types the Enter
            }
            cp = '\n';
        }

        char ascii[4] = {};
        size_t count = asciiForCodePoint(cp, ascii);
        if (count == 0 && cp < 0x80) {
            ascii[0] = static_cast<char>(cp);
            count = 1;
        }

        HidKey keys[4];
        size_t key_count = 0;
        bool has_keys = (count > 0);
        for (size_t i = 0; i < count; ++i) {
            keys[key_count] = asciiToHid(static_cast<unsigned char>(ascii[i]));
            if (keys[key_count].keycode == 0) {
                has_keys = false;
                break;
            }
            ++key_count;
        }

        if (has_keys) {
            for (size_t i = 0; i < key_count && step == Step::Ok; ++i) {
                step = typeKey(session, keys[i].keycode, keys[i].modifiers);
            }
        } else {
            // A control character, or a character of a language that the device cannot type
            ++result.unsupported;
        }
        ++result.sent;

        if (session.on_progress && esp_timer_get_time() >= next_progress_us) {
            next_progress_us = esp_timer_get_time() + kProgressIntervalUs;
            session.on_progress(result.sent, result.total);
        }
    }

    // A stopped or failed send can leave a key down. Release the keys when the computer still
    // takes reports.
    if (step != Step::Ok) {
        releaseKeys(session);
    }

    result.complete = (step == Step::Ok);
    switch (step) {
        case Step::Ok:
            result.error = SendError::None;
            break;
        case Step::Stopped:
            result.error = SendError::Stopped;
            break;
        case Step::NoHost:
            result.error = SendError::NoHost;
            break;
        case Step::UsbError:
            result.error = SendError::UsbError;
            break;
    }

    ESP_LOGI(TAG, "Send ended: %s, %zu of %zu characters, %zu without a key",
             result.complete ? "complete" : "not complete", result.sent, result.total,
             result.unsupported);

    running_.store(false);
    switchToHostMode();
}
