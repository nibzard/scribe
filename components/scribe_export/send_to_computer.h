#pragma once

#include <esp_err.h>
#include <atomic>
#include <functional>
#include <string>

// Why a send did not type the full text
enum class SendError {
    None,     // The device typed the text
    Stopped,  // The user stopped the send
    NoHost,   // The computer did not set up the device in time, or it disconnected the device
    UsbError  // The computer stopped taking the key reports
};

// The outcome of one send
struct SendResult {
    bool complete = false;
    SendError error = SendError::None;
    size_t sent = 0;         // characters that the device handled before the send ended
    size_t total = 0;        // characters in the text
    size_t unsupported = 0;  // characters without a key on a USB keyboard; the device did not type them
};

// "Send to Computer": the device acts as a USB keyboard and types the text into the computer.
//
// The device sends a USB HID usage for each character. The computer changes the usage to a
// character with its own keyboard layout. The table of this file is correct for the US layout.
// Letters, digits, space, Enter, and Tab are the same in most other layouts.
//
// Known limit: section 6.7 of SPECS.md. When the Tab5 has one USB controller for the keyboard
// and for the computer, the computer sees the device only after the keyboard is unplugged.
class SendToComputer {
public:
    // The send task calls this function one time when the send ends. The function runs in the
    // send task. It must not call LVGL: send an event to the UI task.
    using SendCompleteCallback = std::function<void(const SendResult& result)>;
    // The send task calls this function during the send, at most two times in one second.
    using SendProgressCallback = std::function<void(size_t sent, size_t total)>;

    static SendToComputer& getInstance();

    // Type the text. The function returns at once. A background task types. The task takes
    // `text`: give a buffer that nobody else needs with `std::move`, and the task makes no
    // copy of it.
    // The USB keyboard host stops while the device types. It starts again when the send ends.
    //   ESP_ERR_NOT_SUPPORTED  The build has no USB HID device.
    //   ESP_ERR_INVALID_STATE  A stopped send did not end yet.
    //   ESP_ERR_NO_MEM         No memory for the task or the text.
    esp_err_t start(std::string text, SendCompleteCallback callback,
                    SendProgressCallback progress = nullptr);

    // Stop the send. The function returns at once. The complete callback follows with
    // SendError::Stopped.
    void stop();

    // True from `start` until the send ended and the keyboard host started again
    bool isRunning() const { return running_.load(); }

    // True while the device types on the computer
    bool isDeviceModeActive() const { return device_mode_active_.load(); }

private:
    SendToComputer() = default;
    ~SendToComputer() = default;

    // One send. `start` allocates the object, the send task owns it and deletes it.
    struct Session {
        uint32_t id = 0;
        std::string text;
        SendCompleteCallback on_complete;
        SendProgressCallback on_progress;
        SendResult result;
        bool host_seen = false;  // The computer set up the device one time
    };

    // The state of the send task after one step
    enum class Step : uint8_t { Ok, Stopped, NoHost, UsbError };

    std::atomic<bool> running_{false};
    std::atomic<bool> device_mode_active_{false};
    std::atomic<bool> keyboard_was_running_{false};
    // The number of the send that runs, and the number of the send that must stop
    std::atomic<uint32_t> current_session_{0};
    std::atomic<uint32_t> stop_session_{0};
    uint32_t session_counter_ = 0;        // The UI task changes it
    Session* pending_session_ = nullptr;  // `start` gives the object to the send task

    // Stop the keyboard host, and make sure that the USB device stack is installed
    esp_err_t switchToDeviceMode();
    // Start the keyboard host again when it ran before the send
    void switchToHostMode();

    static void sendTask(void* arg);
    void runSession(Session& session);
    // Type one key: press it in one report, release it in the next report
    Step typeKey(Session& session, uint8_t keycode, uint8_t modifiers);
    // Send one report without keys
    Step releaseKeys(Session& session);
    // Wait until the computer took the last report and the endpoint is free
    Step waitForEndpoint(Session& session, int64_t timeout_us, bool allow_stop = true);
    bool postReport(uint8_t modifiers, uint8_t keycode);
};
