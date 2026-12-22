#include "diagnostics_report.h"
#include "app_build_info.h"
#include "diagnostics_text.h"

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

}  // namespace

// The function reads the hardware and the services on the device. `formatDiagnosticsReport()`
// makes the text.
std::string buildDiagnosticsReport(const AppSettings& settings) {
    Battery& battery = Battery::getInstance();
    WiFiManager& wifi = WiFiManager::getInstance();
    AudioManager& audio = AudioManager::getInstance();
    ImuManager& imu = ImuManager::getInstance();
    StorageManager& storage = StorageManager::getInstance();

    DiagnosticsFacts facts;
    facts.version = scribeVersion();
    facts.time_iso = getCurrentTimeISO();

    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    switch (chip_info.model) {
        case CHIP_ESP32P4:
            facts.chip_name = "ESP32-P4";
            break;
        case CHIP_ESP32S3:
            facts.chip_name = "ESP32-S3";
            break;
        default:
            facts.chip_name = "Unknown";
            break;
    }
    facts.cores = chip_info.cores;
    facts.cpu_mhz = esp_clk_cpu_freq() / 1000000;
    uint32_t flash_size = 0;
    if (esp_flash_get_size(nullptr, &flash_size) != ESP_OK) {
        flash_size = 0;
    }
    facts.flash_mb = flash_size / (1024U * 1024U);
    facts.internal_free_kb = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    facts.internal_total_kb = heap_caps_get_total_size(MALLOC_CAP_INTERNAL) / 1024;
    facts.internal_largest_kb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
    facts.psram_total_kb = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024;
    facts.has_psram = facts.psram_total_kb > 0;
    if (facts.has_psram) {
        facts.psram_free_kb = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
        facts.psram_largest_kb = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024;
    }
    facts.uptime_s = static_cast<uint64_t>(esp_timer_get_time() / 1000000);
    facts.idf_version = esp_get_idf_version();

    facts.card_mounted = storage.isMounted();
    facts.card_suspended = storage.isSuspended();
    facts.card_free_mb = static_cast<uint32_t>(storage.getFreeSpace() / (1024U * 1024U));

    facts.battery_percent = battery.getPercentage();
    facts.battery_charging = battery.isCharging();

    facts.wifi_enabled = wifi.isEnabled();
    facts.wifi_connected = wifi.isConnected();
    if (wifi.isConnected()) {
        facts.ssid = wifi.getSSID();
    }

    facts.speaker_ready = audio.hasSpeaker();
    facts.microphones_ready = audio.hasMicrophones();
    facts.imu_ready = imu.isAvailable();

    facts.theme_id = settings.theme_id;
    facts.font_size = settings.font_size;
    facts.keyboard_layout = getLayoutName(intToLayout(settings.keyboard_layout));
    facts.keyboard_layout_value = settings.keyboard_layout;
    facts.auto_sleep = settings.auto_sleep;
    facts.orientation_label = orientationLabel(settings.display_orientation);
    facts.backup_enabled = settings.backup_enabled;
    facts.wifi_auto = settings.wifi_mode == WifiMode::Auto;

    return formatDiagnosticsReport(facts);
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
