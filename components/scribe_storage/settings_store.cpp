#include "settings_store.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "file_io.h"
#include <cJSON.h>
#include <esp_log.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

static const char* TAG = "SCRIBE_SETTINGS_STORE";
namespace {
constexpr int kFontSizeMin = 14;
constexpr int kFontSizeMax = 240;
constexpr int kLegacyFontSizes[] = {14, 16, 20};
constexpr int kUiScaleMin = 50;
constexpr int kUiScaleMax = 150;
constexpr int kMarginMin = 0;
constexpr int kMarginMax = 2;
constexpr int kBrightnessMin = 0;
constexpr int kBrightnessMax = 100;
// A number for each target of the backup, in settings.json
constexpr int kBackupProviderRepository = 0;
constexpr int kBackupProviderGist = 1;
constexpr size_t kMaxBackupOwnerLength = 39;
constexpr size_t kMaxBackupRepoLength = 100;
constexpr size_t kMaxBackupBranchLength = 255;

int normalizeAutosaveInterval(int value) {
    constexpr size_t kIntervalCount =
        sizeof(SettingsDefaults::kAutosaveIntervalOptions) /
        sizeof(SettingsDefaults::kAutosaveIntervalOptions[0]);
    for (size_t i = 0; i < kIntervalCount; ++i) {
        if (SettingsDefaults::kAutosaveIntervalOptions[i] == value) {
            return value;
        }
    }
    return SettingsDefaults::kAutosaveIntervalDefault;
}
}  // namespace

SettingsStore& SettingsStore::getInstance() {
    static SettingsStore instance;
    return instance;
}

esp_err_t SettingsStore::init() {
    ESP_LOGI(TAG, "Initializing settings store");
    return ESP_OK;
}

esp_err_t SettingsStore::load(AppSettings& settings) {
    std::string content;
    esp_err_t read_ret = scribe::readWholeFile(SCRIBE_SETTINGS_JSON, content, scribe::kMaxSettingsBytes);
    if (read_ret == ESP_ERR_NOT_FOUND) {
        // A write of the settings stopped before the new file was in place. The complete text
        // of that write, or the previous file, comes back before the device makes defaults.
        if (scribe::recoverAtomicWrite(SCRIBE_SETTINGS_JSON, scribe::isCompleteJson, scribe::kMaxSettingsBytes) !=
            scribe::FileRecovery::None) {
            read_ret = scribe::readWholeFile(SCRIBE_SETTINGS_JSON, content, scribe::kMaxSettingsBytes);
        }
    }
    if (read_ret == ESP_ERR_NOT_FOUND) {
        if (scribe::pathExists(SCRIBE_SETTINGS_JSON ".old") ||
            scribe::pathExists(SCRIBE_SETTINGS_JSON ".tmp")) {
            ESP_LOGE(TAG, "settings.json is missing and its recovery copy could not be restored");
            settings = AppSettings();
            return ESP_FAIL;
        }
        ESP_LOGW(TAG, "settings.json not found, creating defaults");
        settings = AppSettings();
        save(settings);
        return ESP_ERR_NOT_FOUND;
    }
    if (read_ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot read settings.json: %s", esp_err_to_name(read_ret));
        settings = AppSettings();
        return read_ret;
    }

    cJSON* root = cJSON_Parse(content.c_str());
    if (!root) {
        ESP_LOGE(TAG, "Failed to parse settings.json");
        // Keep the damaged file. The user can look at it on a computer.
        std::string backup = SCRIBE_SETTINGS_JSON ".bak";
        scribe::ioUnlink(backup.c_str());
        bool moved = scribe::ioRename(SCRIBE_SETTINGS_JSON, backup.c_str()) == 0;
        if (!moved && scribe::findNewFilePath(SCRIBE_SETTINGS_JSON ".bak", "", backup)) {
            moved = scribe::ioRename(SCRIBE_SETTINGS_JSON, backup.c_str()) == 0;
        }
        if (!moved) {
            ESP_LOGE(TAG, "Cannot move damaged settings.json aside; keeping recovery files intact");
            settings = AppSettings();
            return ESP_FAIL;
        }
        // The file of a stopped write can be there: the complete temporary file, or the
        // previous file. The device uses that file before it makes the defaults.
        content.clear();
        if (scribe::recoverAtomicWrite(SCRIBE_SETTINGS_JSON, scribe::isCompleteJson, scribe::kMaxSettingsBytes) !=
                scribe::FileRecovery::None &&
            scribe::readWholeFile(SCRIBE_SETTINGS_JSON, content, scribe::kMaxSettingsBytes) == ESP_OK) {
            root = cJSON_Parse(content.c_str());
        }
        if (!root) {
            ESP_LOGE(TAG, "The settings are the defaults");
            settings = AppSettings();
            return ESP_FAIL;
        }
    }

    settings = AppSettings();

    int settings_version = 1;
    cJSON* version = cJSON_GetObjectItem(root, "version");
    if (cJSON_IsNumber(version)) {
        settings_version = version->valueint;
    }

    cJSON* theme_id = cJSON_GetObjectItem(root, "theme_id");
    if (cJSON_IsString(theme_id) && theme_id->valuestring) {
        settings.theme_id = theme_id->valuestring;
    } else {
        cJSON* dark = cJSON_GetObjectItem(root, "dark_theme");
        if (cJSON_IsBool(dark)) {
            settings.theme_id = cJSON_IsTrue(dark) ? "scribe_dark" : "scribe_light";
        }
    }
    if (settings.theme_id.empty()) {
        settings.theme_id = "dracula";
    }

    cJSON* editor_font = cJSON_GetObjectItem(root, "editor_font");
    if (cJSON_IsString(editor_font) && editor_font->valuestring) {
        settings.editor_font_id = editor_font->valuestring;
    }
    if (settings.editor_font_id.empty()) {
        settings.editor_font_id = "montserrat";
    }

    cJSON* font = cJSON_GetObjectItem(root, "font_size");
    if (cJSON_IsNumber(font)) {
        settings.font_size = font->valueint;
    }
    if (settings_version < 4) {
        if (settings.font_size >= 0 &&
            settings.font_size < static_cast<int>(sizeof(kLegacyFontSizes) / sizeof(kLegacyFontSizes[0]))) {
            settings.font_size = kLegacyFontSizes[settings.font_size];
        }
    }
    if (settings.font_size < kFontSizeMin) {
        settings.font_size = kFontSizeMin;
    } else if (settings.font_size > kFontSizeMax) {
        settings.font_size = kFontSizeMax;
    }

    cJSON* margin = cJSON_GetObjectItem(root, "editor_margin");
    if (cJSON_IsNumber(margin)) {
        settings.editor_margin = margin->valueint;
    }
    if (settings.editor_margin < kMarginMin || settings.editor_margin > kMarginMax) {
        settings.editor_margin = 1;
    }

    cJSON* typewriter = cJSON_GetObjectItem(root, "typewriter_mode");
    if (cJSON_IsBool(typewriter)) {
        settings.typewriter_mode = cJSON_IsTrue(typewriter);
    }

    cJSON* ui_scale = cJSON_GetObjectItem(root, "ui_scale");
    if (cJSON_IsNumber(ui_scale)) {
        settings.ui_scale = ui_scale->valueint;
    }
    if (settings.ui_scale < kUiScaleMin) {
        settings.ui_scale = kUiScaleMin;
    } else if (settings.ui_scale > kUiScaleMax) {
        settings.ui_scale = kUiScaleMax;
    }

    cJSON* layout = cJSON_GetObjectItem(root, "keyboard_layout");
    if (cJSON_IsNumber(layout)) {
        settings.keyboard_layout = layout->valueint;
    }
    // A number without a layout (a file of a newer firmware, or a damaged file) gives the
    // default: US.
    if (settings.keyboard_layout < 0 || settings.keyboard_layout >= SettingsDefaults::kKeyboardLayoutCount) {
        settings.keyboard_layout = SettingsDefaults::kKeyboardLayoutDefault;
    }

    cJSON* sleep = cJSON_GetObjectItem(root, "auto_sleep");
    if (cJSON_IsNumber(sleep)) {
        settings.auto_sleep = sleep->valueint;
    }

    cJSON* orientation = cJSON_GetObjectItem(root, "display_orientation");
    if (cJSON_IsNumber(orientation)) {
        int value = orientation->valueint;
        if (settings_version < 2) {
            if (value == 0) {
                settings.display_orientation = 1;
            } else if (value == 1) {
                settings.display_orientation = 2;
            } else {
                settings.display_orientation = 0;
            }
        } else {
            settings.display_orientation = value;
        }
    }
    if (settings.display_orientation < 0 || settings.display_orientation > 4) {
        settings.display_orientation = 0;
    }

    cJSON* wifi_mode = cJSON_GetObjectItem(root, "wifi_mode");
    if (cJSON_IsString(wifi_mode) && wifi_mode->valuestring) {
        settings.wifi_mode = std::string(wifi_mode->valuestring) == "auto" ? WifiMode::Auto
                                                                           : WifiMode::Off;
    } else {
        // A file of an older version has the switch of the WiFi. On is Auto.
        cJSON* wifi_enabled = cJSON_GetObjectItem(root, "wifi_enabled");
        if (cJSON_IsBool(wifi_enabled)) {
            settings.wifi_mode = cJSON_IsTrue(wifi_enabled) ? WifiMode::Auto : WifiMode::Off;
        }
    }

    cJSON* brightness = cJSON_GetObjectItem(root, "brightness");
    if (cJSON_IsNumber(brightness)) {
        settings.brightness = brightness->valueint;
    }
    if (settings.brightness < kBrightnessMin) {
        settings.brightness = kBrightnessMin;
    } else if (settings.brightness > kBrightnessMax) {
        settings.brightness = kBrightnessMax;
    }

    cJSON* backup = cJSON_GetObjectItem(root, "backup_enabled");
    if (cJSON_IsBool(backup)) {
        settings.backup_enabled = cJSON_IsTrue(backup);
    }

    cJSON* backup_provider = cJSON_GetObjectItem(root, "backup_provider");
    if (cJSON_IsNumber(backup_provider)) {
        settings.backup_provider = backup_provider->valueint;
    }
    if (settings.backup_provider != kBackupProviderRepository &&
        settings.backup_provider != kBackupProviderGist) {
        settings.backup_provider = kBackupProviderRepository;
    }

    // A string of a wrong type or with a wrong length gets the default value.
    cJSON* backup_owner = cJSON_GetObjectItem(root, "backup_repo_owner");
    if (cJSON_IsString(backup_owner) && backup_owner->valuestring &&
        strlen(backup_owner->valuestring) <= kMaxBackupOwnerLength) {
        settings.backup_repo_owner = backup_owner->valuestring;
    }
    cJSON* backup_repo = cJSON_GetObjectItem(root, "backup_repo_name");
    if (cJSON_IsString(backup_repo) && backup_repo->valuestring &&
        strlen(backup_repo->valuestring) <= kMaxBackupRepoLength) {
        settings.backup_repo_name = backup_repo->valuestring;
    }
    cJSON* backup_branch = cJSON_GetObjectItem(root, "backup_branch");
    if (cJSON_IsString(backup_branch) && backup_branch->valuestring &&
        strlen(backup_branch->valuestring) <= kMaxBackupBranchLength) {
        settings.backup_branch = backup_branch->valuestring;
    }
    if (settings.backup_branch.empty()) {
        settings.backup_branch = "main";
    }
    if (settings.backup_provider == kBackupProviderGist) {
        // A Gist is not in a repository.
        settings.backup_repo_owner.clear();
        settings.backup_repo_name.clear();
    }

    cJSON* autosave_interval = cJSON_GetObjectItem(root, "autosave_interval");
    if (cJSON_IsNumber(autosave_interval)) {
        settings.autosave_interval = autosave_interval->valueint;
    }
    settings.autosave_interval = normalizeAutosaveInterval(settings.autosave_interval);

    cJSON_Delete(root);
    ESP_LOGI(TAG, "Settings loaded: theme=%s, font=%d, ui_scale=%d, sleep=%d",
             settings.theme_id.c_str(),
             settings.font_size,
             settings.ui_scale,
             settings.auto_sleep);

    return ESP_OK;
}

esp_err_t SettingsStore::save(const AppSettings& settings) {
    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t dir_ret = storage.ensureDirectories();
    if (dir_ret != ESP_OK) {
        return dir_ret;
    }

    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", 9);
    const char* theme_id = settings.theme_id.empty() ? "dracula" : settings.theme_id.c_str();
    cJSON_AddStringToObject(root, "theme_id", theme_id);
    const char* editor_font = settings.editor_font_id.empty() ? "montserrat" : settings.editor_font_id.c_str();
    cJSON_AddStringToObject(root, "editor_font", editor_font);
    cJSON_AddNumberToObject(root, "font_size", settings.font_size);
    cJSON_AddNumberToObject(root, "editor_margin", settings.editor_margin);
    cJSON_AddBoolToObject(root, "typewriter_mode", settings.typewriter_mode);
    cJSON_AddNumberToObject(root, "ui_scale", settings.ui_scale);
    cJSON_AddNumberToObject(root, "keyboard_layout", settings.keyboard_layout);
    cJSON_AddNumberToObject(root, "auto_sleep", settings.auto_sleep);
    cJSON_AddNumberToObject(root, "display_orientation", settings.display_orientation);
    cJSON_AddStringToObject(root, "wifi_mode",
                             settings.wifi_mode == WifiMode::Auto ? "auto" : "off");
    cJSON_AddNumberToObject(root, "brightness", settings.brightness);
    cJSON_AddBoolToObject(root, "backup_enabled", settings.backup_enabled);
    cJSON_AddNumberToObject(root, "backup_provider", settings.backup_provider);
    cJSON_AddStringToObject(root, "backup_repo_owner", settings.backup_repo_owner.c_str());
    cJSON_AddStringToObject(root, "backup_repo_name", settings.backup_repo_name.c_str());
    cJSON_AddStringToObject(root, "backup_branch", settings.backup_branch.c_str());
    cJSON_AddNumberToObject(root, "autosave_interval", settings.autosave_interval);

    char* json_str = cJSON_Print(root);
    cJSON_Delete(root);
    if (!json_str) {
        return ESP_FAIL;
    }

    esp_err_t ret = scribe::writeFileAtomically(SCRIBE_SETTINGS_JSON, json_str, strlen(json_str));
    free(json_str);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot write settings.json: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGD(TAG, "Settings saved");
    return ESP_OK;
}
