#pragma once

#include "key_event.h"
#include "key_report_tracker.h"
#include "key_repeater.h"
#include "keymap.h"
#include <esp_err.h>
#include <functional>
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

// Callback type for key events
using KeyCallback = std::function<void(const KeyEvent&)>;

// USB HID host keyboard driver
// Two tasks serve the USB host. The lib task handles the events of the port (a device that
// connects or disconnects) and blocks until one comes. The keyboard task handles the reports
// of the device and the repeat of a held key, and calls the callback. Without a held key, it
// blocks until a report comes. A key that the user holds repeats (see KeyRepeater). The
// Space key does not repeat, because the user holds it to show the HUD.
class KeyboardHost {
public:
    static KeyboardHost& getInstance();

    // Initialize USB HID host
    esp_err_t init();

    // Register callback for key events
    void setCallback(KeyCallback callback) { callback_ = callback; }

    // Start processing keyboard input
    esp_err_t start();

    // Stop processing
    esp_err_t stop();

    bool isConnected() const { return connected_.load(); }
    bool isRunning() const { return running_.load(); }

private:
    KeyboardHost();
    ~KeyboardHost() = default;

    // Makes the event for a key and sends it to the callback.
    void handleKey(uint8_t usage, bool pressed, uint8_t modifiers);

    // Sends the next repeat event when the repeat time is over.
    void emitAutoRepeat();

    KeyCallback callback_;
    KeyReportTracker tracker_;
    KeyTextMapper mapper_;
    KeyRepeater repeater_;
    uint8_t repeat_usage_ = 0;            // The key that repeats, or 0
    uint8_t repeat_press_modifiers_ = 0;  // Modifiers at the press of that key
    uint8_t repeat_modifiers_ = 0;        // Modifiers now
    char repeat_text_[5] = {};            // Text of the press of that key
    std::atomic<bool> connected_{false};
    std::atomic<bool> running_{false};

    // HID device handle
    hid_host_device_handle_t hid_device_handle_{nullptr};
    uint8_t device_subclass_{0};
    uint8_t device_proto_{0};
    bool report_len_warned_{false};

    // HID report parsing
    void parseHIDReport(const uint8_t* report, size_t len);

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

    // Task entry point
    static void keyboardHostTask(void* arg);

    // Entry point of the task that handles the events of the USB host library
    static void usbLibTask(void* arg);
};
