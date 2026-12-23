#pragma once

// ABOUTME: Host stand-in for the FreeRTOS header, for the test of the USB keyboard host.
// ABOUTME: It has the types and the constants that the keyboard host names.

#include <stdint.h>

typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdFAIL 0

// The configuration of the device has 100 ticks in one second.
#define configTICK_RATE_HZ 100
#define portMAX_DELAY 0xFFFFFFFFUL
#define pdMS_TO_TICKS(ms) ((TickType_t)((ms) * configTICK_RATE_HZ / 1000))
