#include "diagnostics_report.h"
#include "app_build_info.h"

#include "battery.h"
#include "audio_manager.h"
#include "imu_manager.h"
#include "rtc_time.h"
#include "wifi_manager.h"
#include "file_utils.h"
#include "storage_manager.h"
#include "localization.h"
#include "keymap.h"
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_private/esp_clk.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

static const char* TAG = "SCRIBE_DIAGNOSTICS";

namespace {

const char* orientationLabel(int value) {
    Strings& strings = Strings::getInstance();
    switch (value) {
        case 0:
            return strings.get("settings.orientation_auto");
        case 1:
            return strings.get("settings.orientation_landscape");
        case 2:
            return strings.get("settings.orientation_portrait");
        case 3:
            return strings.get("settings.orientation_landscape_inverted");
        case 4:
            return strings.get("settings.orientation_portrait_inverted");
        default:
            return strings.get("settings.orientation_auto");
    }
}

// Add one formatted line to the report
void appendLine(std::string& out, const char* format, ...) __attribute__((format(printf, 2, 3)));
void appendLine(std::string& out, const char* format, ...) {
    char buf[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    out += buf;
    out += '\n';
}

const char* yesNo(bool value) {
    return value ? "yes" : "no";
}

}  // namespace

std::string buildDiagnosticsReport(const AppSettings& settings) {
    std::string report;
    report.reserve(2048);

    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    const char* chip_name = "Unknown";
    switch (chip_info.model) {
        case CHIP_ESP32P4:
            chip_name = "ESP32-P4";
            break;
        case CHIP_ESP32S3:
            chip_name = "ESP32-S3";
            break;
        default:
            break;
    }

    uint32_t flash_size = 0;
    if (esp_flash_get_size(nullptr, &flash_size) != ESP_OK) {
        flash_size = 0;
    }

    Battery& battery = Battery::getInstance();
    WiFiManager& wifi = WiFiManager::getInstance();
    AudioManager& audio = AudioManager::getInstance();
    ImuManager& imu = ImuManager::getInstance();
    StorageManager& storage = StorageManager::getInstance();

    appendLine(report, "Scribe diagnostics");
    appendLine(report, "Version: %s", scribeVersion());
    appendLine(report, "Timestamp: %s", getCurrentTimeISO().c_str());
    report += '\n';

    report += "System\n";
    appendLine(report, "Chip: %s (%d cores)", chip_name, chip_info.cores);
    appendLine(report, "CPU: %d MHz", esp_clk_cpu_freq() / 1000000);
    appendLine(report, "Flash: %lu MB",
               static_cast<unsigned long>(flash_size / (1024U * 1024U)));
    {
        size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
        size_t internal_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL) / 1024;
        size_t internal_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
        appendLine(report, "Internal RAM: %zu/%zu KB (largest %zu)",
                   internal_free, internal_total, internal_largest);
    }
    {
        size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024;
        if (psram_total > 0) {
            size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
            size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024;
            appendLine(report, "PSRAM: %zu/%zu KB (largest %zu)",
                       psram_free, psram_total, psram_largest);
        } else {
            appendLine(report, "PSRAM: not available");
        }
    }
    appendLine(report, "Uptime: %llu s", esp_timer_get_time() / 1000000);
    appendLine(report, "ESP-IDF: %s", esp_get_idf_version());
    report += '\n';

    report += "Storage\n";
    appendLine(report, "SD card: %s",
               storage.isMounted() ? (storage.isSuspended() ? "Not available" : "Mounted")
                                   : "Not mounted");
    appendLine(report, "Free space: %zu MB",
               storage.isMounted() ? storage.getFreeSpace() / (1024U * 1024U) : 0);
    report += '\n';

    report += "Battery\n";
    appendLine(report, "Charge: %d%% %s", battery.getPercentage(),
               battery.isCharging() ? "(Charging)" : "");
    report += '\n';

    report += "WiFi\n";
    appendLine(report, "Enabled: %s", yesNo(wifi.isEnabled()));
    appendLine(report, "Connected: %s", yesNo(wifi.isConnected()));
    if (wifi.isConnected()) {
        std::string ssid = wifi.getSSID();
        if (!ssid.empty()) {
            appendLine(report, "SSID: %s", ssid.c_str());
        }
    }
    report += '\n';

    report += "Audio/IMU\n";
    appendLine(report, "Speaker: %s", yesNo(audio.hasSpeaker()));
    appendLine(report, "Microphones: %s", yesNo(audio.hasMicrophones()));
    appendLine(report, "IMU: %s", imu.isAvailable() ? "ready" : "not detected");
    report += '\n';

    report += "Settings\n";
    appendLine(report, "Theme: %s", settings.theme_id.c_str());
    appendLine(report, "Font size: %d", settings.font_size);
    appendLine(report, "Keyboard layout: %s (%d)", getLayoutName(intToLayout(settings.keyboard_layout)),
               settings.keyboard_layout);
    appendLine(report, "Auto-sleep: %d", settings.auto_sleep);
    appendLine(report, "Orientation: %s", orientationLabel(settings.display_orientation));
    appendLine(report, "Backup enabled: %s", yesNo(settings.backup_enabled));
    appendLine(report, "WiFi mode: %s",
               settings.wifi_mode == WifiMode::Auto ? "auto" : "off");

    return report;
}

esp_err_t writeDiagnosticsReport(const std::string& report) {
    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended()) {
        ESP_LOGW(TAG, "The SD card is not available");
        return ESP_ERR_INVALID_STATE;
    }

    struct stat st;
    if (stat(SCRIBE_LOGS_DIR, &st) != 0) {
        mkdir(SCRIBE_LOGS_DIR, 0755);
    }

    // The file name has the date and the time. A report never overwrites an older report.
    time_t now = time(nullptr);
    struct tm* tm_info = localtime(&now);
    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", tm_info);

    std::string path;
    if (!scribe::findNewFilePath(std::string(SCRIBE_LOGS_DIR) + "/diagnostics-" + timestamp,
                                 ".txt", path)) {
        return ESP_FAIL;
    }

    esp_err_t ret = scribe::writeNewFile(path, report);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot write %s: %s", path.c_str(), esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "Report written to %s (%zu bytes)", path.c_str(), report.size());
    return ESP_OK;
}
