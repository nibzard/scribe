#include "diagnostics_report.h"
#include "app_build_info.h"
#include "diagnostics_text.h"

#include "diagnostics_facts.h"
#include "file_utils.h"
#include "storage_manager.h"
#include "localization.h"
#include "keymap.h"
#include <esp_log.h>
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

// The function reads the facts of the device (`readDeviceFacts()`) and the settings, on the UI
// task. `formatDiagnosticsReport()` makes the text.
std::string buildDiagnosticsReport(const AppSettings& settings) {
    DiagnosticsFacts facts;
    facts.version = scribeVersion();
    facts.device = readDeviceFacts();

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
