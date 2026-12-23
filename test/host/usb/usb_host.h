#pragma once

// ABOUTME: Host stand-in for the header of the USB host library, for the test of the USB
// ABOUTME: keyboard host. It has the configuration and the functions that the keyboard host calls.

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_INTR_FLAG_LEVEL1 (1 << 1)

#define USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS 0x01
#define USB_HOST_LIB_EVENT_FLAGS_ALL_FREE 0x02

// The keyboard host sets `intr_flags` only.
typedef struct {
    bool skip_phy_setup;
    bool root_port_unpowered;
    int intr_flags;
} usb_host_config_t;

esp_err_t usb_host_install(const usb_host_config_t* config);
esp_err_t usb_host_uninstall(void);

// The task of the library waits in this function until an event comes.
esp_err_t usb_host_lib_handle_events(TickType_t timeout_ticks, uint32_t* event_flags_ret);
esp_err_t usb_host_lib_unblock(void);
esp_err_t usb_host_device_free_all(void);

#ifdef __cplusplus
}
#endif
