#pragma once

// ABOUTME: Host stand-in for the ESP-IDF SDMMC host header of the storage tests.
// ABOUTME: storage_manager.h names these two types; the host tests need no driver.

struct sdmmc_card_t;

struct sdmmc_host_t {
    int flags;
};
