#pragma once

// ABOUTME: Host stand-in for the header of the USB HID host component, for the test of the
// ABOUTME: USB keyboard host. It has the types and the functions that the keyboard host calls.

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <stdint.h>
#include <wchar.h>
#include "hid.h"
#include "usb/usb_host.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HID_STR_DESC_MAX_LENGTH 32

typedef struct hid_interface* hid_host_device_handle_t;

typedef enum {
    HID_HOST_DRIVER_EVENT_CONNECTED = 0x00
} hid_host_driver_event_t;

typedef enum {
    HID_HOST_INTERFACE_EVENT_INPUT_REPORT = 0x00,
    HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR,
    HID_HOST_INTERFACE_EVENT_DISCONNECTED
} hid_host_interface_event_t;

typedef struct {
    uint16_t VID;
    uint16_t PID;
    wchar_t iManufacturer[HID_STR_DESC_MAX_LENGTH];
    wchar_t iProduct[HID_STR_DESC_MAX_LENGTH];
    wchar_t iSerialNumber[HID_STR_DESC_MAX_LENGTH];
} hid_host_dev_info_t;

typedef struct {
    uint8_t addr;
    uint8_t iface_num;
    uint8_t sub_class;
    uint8_t proto;
} hid_host_dev_params_t;

typedef void (*hid_host_driver_event_cb_t)(hid_host_device_handle_t hid_device_handle,
                                           const hid_host_driver_event_t event, void* arg);
typedef void (*hid_host_interface_event_cb_t)(hid_host_device_handle_t hid_device_handle,
                                              const hid_host_interface_event_t event, void* arg);

typedef struct {
    bool create_background_task;
    size_t task_priority;
    size_t stack_size;
    BaseType_t core_id;
    hid_host_driver_event_cb_t callback;
    void* callback_arg;
} hid_host_driver_config_t;

typedef struct {
    hid_host_interface_event_cb_t callback;
    void* callback_arg;
} hid_host_device_config_t;

esp_err_t hid_host_install(const hid_host_driver_config_t* config);
esp_err_t hid_host_uninstall(void);
esp_err_t hid_host_device_open(hid_host_device_handle_t hid_dev_handle,
                               const hid_host_device_config_t* config);
esp_err_t hid_host_device_close(hid_host_device_handle_t hid_dev_handle);

// The function returns ESP_OK after an event, and ESP_ERR_TIMEOUT when the time is over
// without an event. That timeout is a normal result while the user holds a key.
esp_err_t hid_host_handle_events(uint32_t timeout);

esp_err_t hid_host_device_get_params(hid_host_device_handle_t hid_dev_handle,
                                     hid_host_dev_params_t* dev_params);
esp_err_t hid_host_device_get_raw_input_report_data(hid_host_device_handle_t hid_dev_handle,
                                                    uint8_t* data, size_t data_length_max,
                                                    size_t* data_length);
esp_err_t hid_host_device_start(hid_host_device_handle_t hid_dev_handle);
esp_err_t hid_host_get_device_info(hid_host_device_handle_t hid_dev_handle,
                                   hid_host_dev_info_t* dev_info);
esp_err_t hid_class_request_set_idle(hid_host_device_handle_t hid_dev_handle,
                                     uint8_t duration, uint8_t report_id);
esp_err_t hid_class_request_set_protocol(hid_host_device_handle_t hid_dev_handle,
                                         hid_report_protocol_t protocol);

#ifdef __cplusplus
}
#endif
