#pragma once

// ABOUTME: Host stand-in for the HID class header of the USB HID host component.
// ABOUTME: It has the constants that the keyboard host compares.

#include <stdint.h>

typedef enum {
    HID_SUBCLASS_NO_SUBCLASS = 0x00,
    HID_SUBCLASS_BOOT_INTERFACE = 0x01
} hid_subclass_t;

typedef enum {
    HID_PROTOCOL_NONE = 0x00,
    HID_PROTOCOL_KEYBOARD = 0x01,
    HID_PROTOCOL_MOUSE = 0x02
} hid_protocol_t;

typedef enum {
    HID_REPORT_PROTOCOL_BOOT = 0x00,
    HID_REPORT_PROTOCOL_REPORT = 0x01
} hid_report_protocol_t;
