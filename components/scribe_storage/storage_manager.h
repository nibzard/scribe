#pragma once

#include <esp_err.h>
#include <atomic>
#include <string>
#include <stdint.h>
#include <driver/sdmmc_host.h>
#if CONFIG_SCRIBE_WOKWI_SIM
#include <driver/sdspi_host.h>
#endif
#include "sdkconfig.h"

// Storage paths. The host tests define SCRIBE_BASE_PATH as a folder under /tmp.
#ifndef SCRIBE_BASE_PATH
#define SCRIBE_BASE_PATH "/sdcard/Scribe"
#endif
#define SCRIBE_PROJECTS_DIR SCRIBE_BASE_PATH "/Projects"
#define SCRIBE_ARCHIVE_DIR SCRIBE_BASE_PATH "/Archive"
#define SCRIBE_LOGS_DIR SCRIBE_BASE_PATH "/Logs"
#define SCRIBE_EXPORTS_DIR SCRIBE_BASE_PATH "/Exports"

// File paths
#define SCRIBE_LIBRARY_JSON SCRIBE_BASE_PATH "/library.json"
#define SCRIBE_SETTINGS_JSON SCRIBE_BASE_PATH "/settings.json"

// SDMMC pin configuration for Tab5 SD card (4-bit)
#define PIN_SD_D0  39
#define PIN_SD_D1  40
#define PIN_SD_D2  41
#define PIN_SD_D3  42
#define PIN_SD_CMD 44
#define PIN_SD_CLK 43
#define SDMMC_BUS_WIDTH 4
#define SDMMC_LDO_CHAN 4

// Storage manager owns the SD card and the FAT file system on it.
//
// The card and its host stay ready from the first successful mount until the device powers off.
// The file system is mounted on the card for the firmware. USB drive mode releases the file
// system and reads the card directly. A computer and the firmware never use the card at the
// same time.
//
// The functions that mount, release, or format the card run on one task at a time.
class StorageManager {
public:
    static StorageManager& getInstance();

    // Mount the file system. The function initializes the card and its host when necessary.
    esp_err_t init();

    // True when the firmware can read and write files on the card
    bool isMounted() const { return mounted_; }

    // True when the card and its host are ready. The value is also true when the file system
    // is not mounted, for example during USB drive mode.
    bool hasCard() const { return card_ready_; }

    // True while the card is not available to the firmware, for example in USB drive mode
    // or during a format. A save in this time fails; it does not report success.
    bool isSuspended() const { return suspended_; }

    // Suspend/resume storage access (prevents app writes while USB host owns the card)
    void setSuspended(bool suspended) { suspended_ = suspended; }

    // Release the file system and write all changed data to the card. The card and its host
    // stay ready for USB drive mode.
    esp_err_t unmount();

    // Mount the file system on the card
    esp_err_t mountCard();

    // Probe the card again at the next mount. Call the function after `unmount` when the
    // card does not answer: the next mount starts the card host again.
    void invalidateCard() { card_ready_ = false; }

    // Card handle for USB drive mode. The value is valid when `hasCard()` is true.
    sdmmc_card_t* getCard() const { return card_; }

    // Free space in bytes. The value is the last value that `refreshFreeSpace` read.
    size_t getFreeSpace() const { return free_space_.load(); }

    // True after the first read of the free space on this card
    bool hasFreeSpaceValue() const { return has_free_space_.load(); }

    // Read the free space from the card. The read of a large card takes time, thus call the
    // function from the storage task.
    void refreshFreeSpace();

    // Ensure Scribe directory structure exists
    esp_err_t ensureDirectories();

    // Format SD card as FAT (destructive). Requires user confirmation in UI.
    esp_err_t formatCard();

    // Verify card accessibility (dirs + write/read test). Optional detail on failure.
    esp_err_t verifyCard(std::string* detail);

private:
    StorageManager()
        : mounted_(false),
          suspended_(false),
          card_ready_(false),
          card_(nullptr)
#if CONFIG_SCRIBE_WOKWI_SIM
          , bus_initialized_(false),
          device_initialized_(false),
          device_slot_(-1),
          slot_config_(SDSPI_DEVICE_CONFIG_DEFAULT())
#endif
    {
#if CONFIG_SCRIBE_WOKWI_SIM
        slot_config_.host_id = SPI3_HOST;
        slot_config_.gpio_cs = static_cast<gpio_num_t>(PIN_SD_D3);
        slot_config_.gpio_cd = GPIO_NUM_NC;
        slot_config_.gpio_wp = GPIO_NUM_NC;
        slot_config_.gpio_int = GPIO_NUM_NC;
#endif
    }
    ~StorageManager() = default;

    // Tasks read and write these flags from different tasks.
    std::atomic<bool> mounted_;
    std::atomic<bool> suspended_;
    std::atomic<bool> card_ready_;

    // The task that mounts or releases the file system uses these values.
    sdmmc_card_t* card_;
    sdmmc_host_t host_{};
    bool host_initialized_ = false;
    void* pwr_ctrl_handle_ = nullptr;
    uint8_t fat_drive_ = 0xFF;   // Drive number of the card in FatFS, 0xFF when the file system is not registered
    void* fat_fs_ = nullptr;  // The FatFS object of the file system
    std::atomic<size_t> free_space_{0};
    std::atomic<bool> has_free_space_{false};
#if CONFIG_SCRIBE_WOKWI_SIM
    bool bus_initialized_;
    bool device_initialized_;
    int device_slot_;
    sdspi_device_config_t slot_config_;
#endif

    // Initialize the host and probe the card. The function starts again from a clean host
    // when the last probe failed.
    esp_err_t initCard();

    // Mount the file system on the ready card. With the fallback, the function formats a card
    // without a file system.
    esp_err_t mountFileSystem(bool format_if_mount_failed);

    // Format the card and mount the file system again
    esp_err_t formatFileSystem();

    // Remove the file system registration when the mount failed
    void releaseFileSystem();

    // Create Scribe directory structure
    esp_err_t createDirectories();

    // Write/read/delete sanity check on the filesystem
    esp_err_t writeReadTest(std::string* detail);
};
