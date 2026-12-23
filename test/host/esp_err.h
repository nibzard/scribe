#pragma once

// ABOUTME: Host stand-in for the ESP-IDF error header of the host tests.
// ABOUTME: The codes are the codes of ESP-IDF v5.5; the tests compare against them.

#include <stdint.h>

typedef int esp_err_t;

#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_INVALID_SIZE 0x106
#define ESP_ERR_TIMEOUT 0x107

const char* esp_err_to_name(esp_err_t code);
