#include "export_sd.h"
#include "../scribe_storage/storage_manager.h"
#include "../scribe_storage/file_io.h"
#include "../scribe_storage/file_utils.h"
#include <esp_log.h>
#include <stdio.h>
#include <sys/stat.h>
#include <ctime>
#include <unistd.h>

static const char* TAG = "SCRIBE_EXPORT_SD";

// Export directory on SD card
#define EXPORT_DIR SCRIBE_EXPORTS_DIR

// Export to SD card as .txt or .md
esp_err_t exportToSD(const std::string& project_path, const std::string& content, const std::string& extension) {
    // Create export directory if it doesn't exist
    struct stat st;
    if (scribe::ioStat(EXPORT_DIR, &st) != 0) {
        if (scribe::ioMkdir(EXPORT_DIR, 0755) != 0 && scribe::ioStat(EXPORT_DIR, &st) != 0) {
            ESP_LOGE(TAG, "Failed to create export directory %s", EXPORT_DIR);
            return ESP_FAIL;
        }
    }

    // Extract project name from path
    std::string trimmed_path = project_path;
    while (!trimmed_path.empty() && trimmed_path.back() == '/') {
        trimmed_path.pop_back();
    }
    size_t last_slash = trimmed_path.find_last_of('/');
    std::string project_name = (!trimmed_path.empty() && last_slash != std::string::npos)
        ? trimmed_path.substr(last_slash + 1)
        : trimmed_path;
    if (project_name.empty()) {
        project_name = "untitled";
    }

    // Create the file name. Format: PROJECT_NAME_YYYYMMDD_HHMMSS.EXT
    // Two exports in the same second get the names "_2", "_3", and so on. An export never
    // overwrites an older export.
    time_t now = time(nullptr);
    struct tm tm_info{};
    localtime_r(&now, &tm_info);
    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", &tm_info);

    std::string filename;
    if (!scribe::findNewFilePath(std::string(EXPORT_DIR) + "/" + project_name + "_" + timestamp,
                                 extension, filename)) {
        return ESP_FAIL;
    }

    esp_err_t ret = scribe::writeNewFile(filename, content.data(), content.size());
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write export file %s: %s", filename.c_str(),
                 esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "Exported to %s (%zu bytes)", filename.c_str(), content.length());
    return ESP_OK;
}
