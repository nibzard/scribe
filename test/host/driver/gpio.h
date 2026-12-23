#pragma once

// ABOUTME: Host stand-in for the ESP-IDF GPIO header of the test of the battery monitor.
// ABOUTME: tab5_i2c.h names gpio_num_t for the pins of the bus; the test needs no driver.

typedef enum {
    GPIO_NUM_NC = -1,
    GPIO_NUM_0 = 0,
    GPIO_NUM_31 = 31,
    GPIO_NUM_32 = 32,
} gpio_num_t;
