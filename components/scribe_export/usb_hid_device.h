#pragma once

#include <esp_err.h>

// Initialize TinyUSB HID keyboard device stack (Tab5 USB-C OTG).
esp_err_t initUsbHidDevice();

// Deinitialize TinyUSB HID device stack (allows re-init with different descriptors).
esp_err_t deinitUsbHidDevice();

// True between `initUsbHidDevice` and `deinitUsbHidDevice`. The USB drive mode uninstalls the
// stack. Call `initUsbHidDevice` again before the next send.
bool usbHidDeviceIsInstalled();

