// ABOUTME: The storage manager of the host tests: the card is a folder under /tmp.
// ABOUTME: A mount sets a flag and the directories are real. The SDMMC code of the firmware is not here.

#include "storage_manager.h"
#include "file_io.h"
#include "esp_log.h"

#include <cerrno>
#include <sys/stat.h>

static const char* TAG = "SCRIBE_STORAGE";

StorageManager& StorageManager::getInstance() {
    static StorageManager instance;
    return instance;
}

esp_err_t StorageManager::mountCard() {
    card_ready_ = true;
    mounted_ = true;
    return ESP_OK;
}

esp_err_t StorageManager::unmount() {
    mounted_ = false;
    return ESP_OK;
}

// The steps are the steps of `createDirectories` of the firmware. The calls go through the
// file table, thus a test can make the card refuse a folder.
esp_err_t StorageManager::ensureDirectories() {
    if (!mounted_) {
        ESP_LOGE(TAG, "SD card not mounted; cannot ensure directories");
        return ESP_ERR_INVALID_STATE;
    }

    const char* dirs[] = {
        SCRIBE_BASE_PATH,   SCRIBE_PROJECTS_DIR, SCRIBE_ARCHIVE_DIR,
        SCRIBE_LOGS_DIR,    SCRIBE_EXPORTS_DIR,  nullptr,
    };

    for (int i = 0; dirs[i] != nullptr; i++) {
        struct stat st;
        if (scribe::ioStat(dirs[i], &st) == 0) {
            if (!S_ISDIR(st.st_mode)) {
                ESP_LOGE(TAG, "Path exists but is not a directory: %s", dirs[i]);
                return ESP_FAIL;
            }
            continue;
        }
        if (errno != ENOENT) {
            ESP_LOGE(TAG, "Failed to stat directory %s: errno %d", dirs[i], errno);
            return ESP_FAIL;
        }
        if (scribe::ioMkdir(dirs[i], 0755) != 0 && errno != EEXIST) {
            ESP_LOGE(TAG, "Cannot create directory %s: errno %d", dirs[i], errno);
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}
