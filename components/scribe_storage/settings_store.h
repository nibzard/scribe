#pragma once

#include <esp_err.h>
#include <string>

namespace SettingsDefaults {
inline constexpr int kAutosaveIntervalDefault = 1;
inline constexpr int kAutosaveIntervalOptions[] = {1, 2, 3, 5, 10, 15, 30, 60};
}  // namespace SettingsDefaults

// Application settings persistence
// Stores user preferences in /Scribe/settings.json per SPECS.md section 5

struct AppSettings {
    // Theme settings
    std::string theme_id = "dracula";

    // Editor font family id
    std::string editor_font_id = "montserrat";

    // Editor font size in pixels
    int font_size = 16;

    // Editor margins: 0=small, 1=medium, 2=large
    int editor_margin = 1;

    // Typewriter mode: true=centered line, false=normal scroll
    bool typewriter_mode = true;

    // UI scale in percent (50 = current baseline)
    int ui_scale = 50;

    // Keyboard layout (future expansion)
    int keyboard_layout = 0;  // 0=US

    // Auto-sleep: 0=off, 1=5min, 2=15min, 3=30min
    int auto_sleep = 2;  // Default 15 minutes

    // Display orientation: 0=auto (IMU), 1=landscape, 2=portrait,
    // 3=landscape inverted, 4=portrait inverted
    int display_orientation = 0;

    // WiFi enabled
    bool wifi_enabled = false;

    // Screen brightness (0-100)
    int brightness = 50;

    // Cloud backup enabled
    bool backup_enabled = false;

    // Target of the cloud backup: 0 = a file in a GitHub repository, 1 = a secret Gist
    int backup_provider = 0;

    // Owner, name, and branch of the repository of the backup. A Gist needs none of them.
    std::string backup_repo_owner;
    std::string backup_repo_name;
    std::string backup_branch = "main";

    // Autosave interval in minutes
    int autosave_interval = SettingsDefaults::kAutosaveIntervalDefault;
};

class SettingsStore {
public:
    static SettingsStore& getInstance();

    // Initialize settings store
    esp_err_t init();

    // Load settings from NVS
    esp_err_t load(AppSettings& settings);

    // Save settings to NVS
    esp_err_t save(const AppSettings& settings);

private:
    SettingsStore() = default;
    ~SettingsStore() = default;
};
