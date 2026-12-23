#pragma once

// ABOUTME: Host stand-in for the timer header of ESP-IDF, for the test of the USB keyboard host.
// ABOUTME: The test gives the time: a wait that has a time limit makes the clock move.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int64_t esp_timer_get_time(void);

#ifdef __cplusplus
}
#endif
