// ABOUTME: USB HID host keyboard transport. The reports of the USB keyboard go to a KeyPipeline.
// ABOUTME: The keyboard task polls the repeat of the pipeline and sends the events to the callback.
#pragma once

#include "key_pipeline.h"
#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <usb/usb_host.h>
#if defined(__has_include)
#if __has_include(<usb/hid_host.h>)
#include <usb/hid_host.h>
#define SCRIBE_HAS_USB_HID 1
#else
#define SCRIBE_HAS_USB_HID 0
typedef void* hid_host_device_handle_t;
typedef int hid_host_driver_event_t;
typedef int hid_host_interface_event_t;
#endif
#else
#define SCRIBE_HAS_USB_HID 0
typedef void* hid_host_device_handle_t;
typedef int hid_host_driver_event_t;
typedef int hid_host_interface_event_t;
#endif
#include <atomic>
#include <mutex>

// USB HID host keyboard driver. The key logic is in KeyPipeline. The task of this class
// gives the reports to the pipeline and polls its repeat, thus the callback comes from that
// task.
class KeyboardHost {
public:
    static KeyboardHost& getInstance();

    // Install the USB host library and the HID driver. `start` makes no task when this
    // function did not return ESP_OK.
    esp_err_t init();

    // Register callback for key events
    void setCallback(KeyCallback callback) { pipeline_.setCallback(callback); }

    // Start processing keyboard input. The function makes a task when the task is not
    // there. Between `stop` and the next `start`, no USB keyboard gives a key.
    esp_err_t start();

    // Stop processing: the keyboard that is open closes, and each key that is down sends
    // its release. The function returns ESP_ERR_TIMEOUT when the task of the USB host
    // library did not stop in one second.
    esp_err_t stop();

    bool isConnected() const { return connected_.load(); }
    bool isRunning() const { return running_.load(); }

private:
    KeyboardHost() = default;
    ~KeyboardHost() = default;

    // Gives a report of the keyboard to the pipeline. A report that the pipeline refuses
    // writes one warning. The host gives no key between `stop` and the next `start`.
    void handleReport(const uint8_t* report, size_t len);

    KeyPipeline pipeline_;
    std::atomic<bool> connected_{false};
    std::atomic<bool> running_{false};
    // True after `init` installed the USB host library and the HID driver.
    std::atomic<bool> initialized_{false};

    // The pipeline belongs to the task of the keyboard, and `stop` resets it from the task
    // that calls `stop`. The mutex keeps the pipeline safe between the two tasks.
    std::mutex pipeline_mutex_;

    // HID device handle
    hid_host_device_handle_t hid_device_handle_{nullptr};
    uint8_t device_subclass_{0};
    uint8_t device_proto_{0};
    bool report_len_warned_{false};

    // USB HID driver callback (device discovery)
    static void hidDriverCallback(hid_host_device_handle_t hid_device_handle,
                                  const hid_host_driver_event_t event,
                                  void* arg);

    // HID keyboard callback
    static void hidHostCallback(hid_host_device_handle_t hid_device_handle,
                                const hid_host_interface_event_t event,
                                void* arg);

    // Open HID keyboard device
    esp_err_t openKeyboardDevice(hid_host_device_handle_t device_handle);

    // Close HID keyboard device
    esp_err_t closeKeyboardDevice();

    // The entry point of the task of the keyboard. The firmware makes the task one time,
    // and the task never ends: the HID driver gives no way to wake a task that waits for
    // events without a time limit.
    static void keyboardHostTask(void* arg);
    std::atomic<bool> keyboard_task_exists_{false};

    // The state of the task that handles the events of the USB host library. `start` makes
    // the task and `stop` lets it leave, thus no second task of that kind comes with a
    // session of "Send to Computer" or with the USB drive mode.
    enum class LibTaskState : uint8_t { Gone, Running, Leaving };
    std::atomic<LibTaskState> lib_task_state_{LibTaskState::Gone};
    // True after one warning about an error of `hid_host_handle_events`.
    bool events_error_warned_{false};

    // Make the task of the library when it is not there. The function returns
    // ESP_ERR_TIMEOUT when the task of an earlier `stop` did not leave in one second.
    esp_err_t startLibTask();
    // Let the task of the library leave, and wait for it.
    esp_err_t stopLibTask();
    // Wait up to one second for the task of the library to be gone.
    bool waitLibTaskGone();

    // The entry point of the task that handles the events of the USB host library.
    static void usbLibTask(void* arg);

    // The host test makes the state of the singleton new between two tests.
    friend struct KeyboardHostTestPeer;
};
