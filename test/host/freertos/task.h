#pragma once

// ABOUTME: Host stand-in for the FreeRTOS task header, for the test of the USB keyboard host.
// ABOUTME: The test defines the three functions and gives the control back with an exception.

#include <freertos/FreeRTOS.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*TaskFunction_t)(void*);
typedef void* TaskHandle_t;

#define tskNO_AFFINITY 0x7FFFFFFF

BaseType_t xTaskCreate(TaskFunction_t function, const char* const name, uint32_t stack_depth,
                       void* parameters, UBaseType_t priority, TaskHandle_t* created_task);
void vTaskDelay(TickType_t ticks);
void vTaskDelete(TaskHandle_t task);

#ifdef __cplusplus
}
#endif
