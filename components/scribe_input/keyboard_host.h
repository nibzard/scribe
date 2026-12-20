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

// USB HID host keyboard driver. The key logic is in KeyPipeline. The task of this class
// gives the reports to the pipeline and polls its repeat, thus the callback comes from that
// task.
class KeyboardHost {
public:
    static KeyboardHost& getInstance();

    // Initialize USB HID host
    esp_err_t init();

    // Register callback for key events
    void setCallback(KeyCallback callback) { pipeline_.setCallback(callback); }

    // Start processing keyboard input
    esp_err_t start();

    // Stop processing
    esp_err_t stop();

    bool isConnected() const { return connected_.load(); }
    bool isRunning() const { return running_.load(); }

private:
    KeyboardHost() = default;
    ~KeyboardHost() = default;

    // Gives a report of the keyboard to the pipeline. A report that the pipeline refuses
    // writes one warning.
    void handleReport(const uint8_t* report, size_t len);

    KeyPipeline pipeline_;
    std::atomic<bool> connected_{false};
    std::atomic<bool> running_{false};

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

    // Task entry point
    static void keyboardHostTask(void* arg);

    // Entry point of the task that handles the events of the USB host library
    static void usbLibTask(void* arg);
};
