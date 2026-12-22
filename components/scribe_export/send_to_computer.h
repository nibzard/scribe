#pragma once

#include "send_text.h"

#include <esp_err.h>
#include <atomic>
#include <functional>
#include <string>

// "Send to Computer": the device acts as a USB keyboard and types the text into the computer.
//
// The loop that changes each character to keys is `sendText` in `send_text.h`. The computer
// must use the US keyboard layout.
//
// Known limit: section 6.7 of SPECS.md. When the Tab5 has one USB controller for the keyboard
// and for the computer, the computer sees the device only after the keyboard is unplugged.
class SendToComputer : private SendSink {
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
        KeyboardLayout layout = KeyboardLayout::US;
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
    Session* typing_session_ = nullptr;   // The session of the send task while it types
    int64_t next_progress_us_ = 0;        // The send task gives the next progress from this time

    // Stop the keyboard host, and make sure that the USB device stack is installed
    esp_err_t switchToDeviceMode();
    // Start the keyboard host again when it ran before the send
    void switchToHostMode();

    static void sendTask(void* arg);
    void runSession(Session& session);
    static SendError errorOf(Step step);

    // The loop of `sendText` calls the three functions below. Only the send task runs that
    // loop, and `typing_session_` is the session of that task in that time.
    SendError typeKey(uint8_t keycode, uint8_t modifiers) override;
    bool stopped() const override;
    void progress(size_t sent, size_t total) override;
    // Type one key: press it in one report, release it in the next report
    Step typeKey(Session& session, uint8_t keycode, uint8_t modifiers);
    // Send one report without keys
    Step releaseKeys(Session& session);
    // Wait until the computer took the last report and the endpoint is free
    Step waitForEndpoint(Session& session, int64_t timeout_us, bool allow_stop = true);
    bool postReport(uint8_t modifiers, uint8_t keycode);
};
